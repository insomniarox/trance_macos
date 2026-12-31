// Does Qt's window show each frame the engine's way of drawing makes, whole
// and in time?
//   window check <seconds>                    every frame Qt reads is the one just drawn
//   window show <seconds> <preset.json>...    the engine, changing presets: how frames come
//   window grab <out.png> <frames> <preset>   the window after so many frames, as bench draws them
// LATE=1 draws only once Qt has handed its frame over: check must then find
// every frame stale. RESIZE=1 changes the window's size all along.
#import <Metal/Metal.h>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickFramebufferObject>
#include <QQuickWindow>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>

#include "audio.h"
#include "engine.h"
#include "preset.h"
#include "shaderworker.h"

namespace {

std::atomic<int> drawn{0}, checked{0}, stale{0}, torn{0}, sizes{0}, wrong{0};
bool late = false, bad = false;

QString spread(std::vector<double> of) {
    if (of.empty())
        return "none";
    std::sort(of.begin(), of.end());
    const auto at = [&](double p) { return of[std::min(of.size() - 1, size_t(p * double(of.size())))]; };
    return QString("middle %1, 99th %2, worst %3 ms over %4").arg(at(.5), 0, 'f', 2).arg(at(.99), 0, 'f', 2).arg(of.back(), 0, 'f', 2).arg(of.size());
}

// Every pixel says the frame's number, after enough work that whoever reads
// it too early finds another.
class Numbers : public QQuickFramebufferObject::Renderer {
public:
    explicit Numbers(QQuickWindow *window) : m_window(window), m_context(QOpenGLContext::currentContext()) {
        QObject::connect(window, &QQuickWindow::afterRendering, &m_here, [this] { read(); }, Qt::DirectConnection);
        QObject::connect(window, &QQuickWindow::afterFrameEnd, &m_here, [this] {
            if (late && m_number) {
                m_context->makeCurrent(nullptr);
                draw();
                QOpenGLFunctions::glFlush();
            }
        }, Qt::DirectConnection);
    }
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override {
        ++sizes;
        return new QOpenGLFramebufferObject(size);
    }
    void render() override {
        ++m_number;
        ++drawn;
        if (!late)
            draw();
    }

private:
    void draw() {
        using GL = QOpenGLFunctions;
        if (!m_program) {
            QString error;
            GL gl;
            m_program = Engine::buildProgram(&gl, false, Engine::screenVertexShader(), R"(
in vec2 v_uv; uniform vec2 u_low; uniform float u_high; uniform int u_work; out vec4 o_color;
void main() {
  float h = v_uv.x + v_uv.y;
  for (int i = 0; i < u_work; ++i) h = abs(sin(h * 1.7 + float(i))) + 0.01;
  o_color = vec4(u_low, u_high, 1.0) + min(h, 0.0);
})", &error);
            if (!m_program)
                qFatal("%s", qPrintable(error));
        }
        GL::glBindFramebuffer(GL_FRAMEBUFFER, framebufferObject()->handle());
        GL::glViewport(0, 0, framebufferObject()->size().width(), framebufferObject()->size().height());
        GL::glUseProgram(m_program);
        GL::glUniform2f(GL::glGetUniformLocation(m_program, "u_low"), float(m_number & 255) / 255, float(m_number >> 8 & 255) / 255);
        GL::glUniform1f(GL::glGetUniformLocation(m_program, "u_high"), float(m_number >> 16 & 255) / 255);
        GL::glUniform1i(GL::glGetUniformLocation(m_program, "u_work"), 60);
        GL::glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    // In Qt's own frame, after it has drawn: what did it have to read?
    void read() {
        if (!m_number)
            return;
        id<MTLTexture> texture = (__bridge id<MTLTexture>)m_context->texture(framebufferObject()->texture());
        id<MTLCommandBuffer> frame = (__bridge id<MTLCommandBuffer>)m_window->rendererInterface()->getResource(
            m_window, QSGRendererInterface::CommandListResource);
        id<MTLBuffer> pixels = [texture.device newBufferWithLength:1024 options:MTLResourceStorageModeShared];
        const int number = m_number;
        m_window->beginExternalCommands();
        id<MTLBlitCommandEncoder> copy = [frame blitCommandEncoder];
        const NSUInteger w = texture.width - 1, h = texture.height - 1;
        const MTLOrigin from[] = {{0, 0, 0}, {w, 0, 0}, {w / 2, h / 2, 0}, {w, h, 0}};
        for (NSUInteger i = 0; i < 4; ++i)
            [copy copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:from[i] sourceSize:MTLSizeMake(1, 1, 1)
                         toBuffer:pixels destinationOffset:i * 256 destinationBytesPerRow:256 destinationBytesPerImage:256];
        [copy endEncoding];
        m_window->endExternalCommands();
        [frame addCompletedHandler:^(id<MTLCommandBuffer> done) {
            wrong += done.error || !texture;
            const auto *bytes = static_cast<const uint8_t *>(pixels.contents);
            int off = 0;
            for (int i = 0; i < 4; ++i)
                off += (bytes[i * 256] | bytes[i * 256 + 1] << 8 | bytes[i * 256 + 2] << 16) != number;
            ++checked;
            stale += off == 4;
            torn += off && off != 4;
        }];
    }

    QQuickWindow *m_window;
    QOpenGLContext *m_context;
    unsigned m_program = 0;
    int m_number = 0;
    QObject m_here;
};

// The engine as the app has it, with bench's sound and time steps. The
// frames that follow a change of preset are counted apart.
class Shown : public QQuickFramebufferObject::Renderer {
public:
    Shown(const QStringList &paths, int limit, QOffscreenSurface *surface) : m_limit(limit) {
        for (const QString &path : paths) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                qFatal("no %s", qPrintable(path));
            m_presets.push_back(presets::compile(QJsonDocument::fromJson(file.readAll()).object()));
        }
        if (limit)
            return;
        m_worker = std::make_unique<ShaderWorker>(surface);
        if (!m_worker->usable())
            qFatal("no worker");
        m_engine.setProgramBuilder(m_worker.get());
    }
    ~Shown() override {
        if (!m_limit) {
            printf("  between frames %s; for 1 s after a change %s\n", qPrintable(spread(m_between[0])), qPrintable(spread(m_between[1])));
            printf("  in the engine  %s; for 1 s after a change %s\n", qPrintable(spread(m_engineMs[0])), qPrintable(spread(m_engineMs[1])));
            printf("  shaders ready after %s\n", qPrintable(spread(m_built)));
        }
        const unsigned error = QOpenGLFunctions::glGetError();
        bad = bad || error || !m_engine.error().isEmpty();
        printf("  %d changes, error %#x %s\n", m_at, error, qPrintable(m_engine.error()));
    }
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override {
        ++sizes;
        return new QOpenGLFramebufferObject(size);
    }
    void render() override {
        if (m_limit && m_frame >= m_limit)
            return;
        if (!m_frame || (!m_limit && m_change.elapsed() > 2000)) {
            m_engine.setPreset(m_presets[size_t(m_at) % m_presets.size()], m_frame ? 0.8 : 0);
            m_at += m_frame > 0;
            m_change.start();
            m_waiting = !m_limit;
        }
        for (int j = 0; j < 800; ++j) {
            const double t = (m_frame * 800 + j) / 48000.0, beat = std::fmod(t, .5);
            m_chunk[size_t(j * 2)] = m_chunk[size_t(j * 2 + 1)] =
                float(.6 * std::exp(-beat * 12) * std::sin(t * 6.2832 * 55) + .15 * std::sin(t * 6.2832 * 440) +
                      .05 * std::sin(t * 6.2832 * 5000));
        }
        m_analyzer.push(m_chunk.data(), 800);
        const AudioFrame heard = m_analyzer.analyze(1.0 / 60);
        const bool counts = m_frame > 60, changed = m_change.elapsed() < 1000;
        if (counts)
            m_between[changed].push_back(double(m_since.nsecsElapsed()) / 1e6);
        m_since.start();
        const QSize size = framebufferObject()->size();
        QElapsedTimer clock;
        clock.start();
        m_engine.render(heard, 1.0 / 60, framebufferObject()->handle(), size.width(), size.height());
        if (counts)
            m_engineMs[changed].push_back(double(clock.nsecsElapsed()) / 1e6);
        if (m_waiting && !m_engine.building()) {
            m_waiting = false;
            m_built.push_back(double(m_change.nsecsElapsed()) / 1e6);
        }
        ++m_frame;
        ++drawn;
    }

private:
    int m_limit;
    Engine m_engine;
    std::unique_ptr<ShaderWorker> m_worker;
    Analyzer m_analyzer;
    std::vector<CompiledPreset> m_presets;
    std::vector<float> m_chunk = std::vector<float>(1600);
    std::vector<double> m_between[2], m_engineMs[2], m_built;
    QElapsedTimer m_since, m_change;
    int m_frame = 0, m_at = 0;
    bool m_waiting = false;
};

class Item : public QQuickFramebufferObject {
public:
    Item(QQuickItem *parent, std::function<Renderer *()> make) : QQuickFramebufferObject(parent), m_make(std::move(make)) {
        setMirrorVertically(true);
        connect(window(), &QQuickWindow::afterAnimating, this, &QQuickItem::update, Qt::QueuedConnection);
    }
    Renderer *createRenderer() const override { return m_make(); }

private:
    std::function<Renderer *()> m_make;
};

} // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
    QGuiApplication app(argc, argv);
    const QStringList arguments = app.arguments();
    const QString mode = arguments.value(1);
    late = qEnvironmentVariableIsSet("LATE");
    QOffscreenSurface surface;
    surface.create();
    auto window = std::make_unique<QQuickWindow>();
    window->setColor(Qt::black);
    const QSize size = mode == "grab" ? QSize(640, 360) : QSize(1280, 720);
    window->resize(size);
    auto *item = new Item(window->contentItem(), [&]() -> QQuickFramebufferObject::Renderer * {
        if (mode == "check")
            return new Numbers(window.get());
        return new Shown(arguments.mid(mode == "grab" ? 4 : 3), mode == "grab" ? arguments.value(3).toInt() : 0, &surface);
    });
    const auto fit = [&] { item->setSize(window->size()); };
    QObject::connect(window.get(), &QQuickWindow::widthChanged, item, fit);
    QObject::connect(window.get(), &QQuickWindow::heightChanged, item, fit);
    fit();
    QTimer resizing, waiting;
    if (qEnvironmentVariableIsSet("RESIZE")) {
        QObject::connect(&resizing, &QTimer::timeout, item, [&, i = 0]() mutable {
            ++i;
            window->resize(size.width() - i % 7 * 40, size.height() - i % 5 * 30);
        });
        resizing.start(50);
    }
    window->show();
    window->raise();
    window->requestActivate();
    QElapsedTimer clock;
    clock.start();
    if (mode == "grab") {
        const int frames = arguments.value(3).toInt();
        QObject::connect(&waiting, &QTimer::timeout, item, [&, frames] {
            if (drawn < frames && clock.elapsed() < 30000)
                return;
            waiting.stop(); // quitting closes the window, which then can't be grabbed
            const QImage image = window->grabWindow().convertToFormat(QImage::Format_RGB32);
            printf("  %d frames, %d x %d\n", drawn.load(), image.width(), image.height());
            bad = drawn != frames || !image.save(arguments.value(2));
            app.quit();
        });
        waiting.start(200);
    } else {
        QTimer::singleShot(1000 * arguments.value(2).toInt(), &app, [&] { app.quit(); });
    }
    app.exec();
    const double seconds = double(clock.elapsed()) / 1000;
    window.reset();
    printf("  %.1f frames a second; checked %d, stale %d, torn %d; %d sizes; errors %d\n", drawn / seconds, checked.load(),
           stale.load(), torn.load(), sizes.load(), wrong.load());
    return bad || wrong || stale || torn || (mode == "check" && !checked);
}

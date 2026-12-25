// SPIKE: does a picture drawn by ANGLE reach Qt Quick's window, whole and in
// time, with Qt Quick drawing with Metal?
//   check <wait|nowait|finish> <work> <seconds>   every frame Qt reads is the one just drawn
//   show  <worker|spot> <seconds> <preset>...     the engine, changing presets: frame times
//   grab  <out.png> <frames> <preset>             one frame of the window, to compare
// The window's size is SPIKE_SIZE, as 1280x720; SPIKE_RESIZE changes it all along.
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>
#include <QtQuick/qsgtexture_platform.h>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "angle.h"
#include "audio.h"
#include "engine.h"
#include "preset.h"
#include "shaderworker.h"

namespace {

using GL = AngleFunctions;
enum class Order { Wait, NoWait, Finish };
Order order = Order::Wait;
// ANGLE draws only once Qt's frame has long been handed over: without waiting
// every frame must be stale.
bool late = false;
std::atomic<int> checked{0}, stale{0}, torn{0}, overrun{0}, resized{0}, gpuErrors{0};

// Where a frame's time went, in ms: the drawing thread's own.
struct Times {
    double sync = 0, sound = 0, engine = 0, flush = 0, wait = 0, frame = 0, since = 0;
} now;
std::vector<Times> all;
double take(QElapsedTimer &clock) {
    const double ms = clock.nsecsElapsed() / 1e6;
    clock.start();
    return ms;
}

struct Content {
    virtual ~Content() = default;
    virtual void draw(unsigned fbo, int width, int height, uint32_t number) = 0;
    virtual bool numbered() const { return false; }
};

QString percentiles(std::vector<double> v) {
    if (v.empty())
        return "none";
    std::sort(v.begin(), v.end());
    const auto at = [&](double p) { return v[std::min(v.size() - 1, size_t(p * double(v.size())))]; };
    return QString("middle %1, 99th %2, worst %3 ms over %4").arg(at(.5), 0, 'f', 2).arg(at(.99), 0, 'f', 2).arg(v.back(), 0, 'f', 2).arg(v.size());
}

// Every pixel says the frame's number, after enough work that a reader who
// doesn't wait comes too early.
struct Numbers : Content {
    unsigned program = 0, vao = 0;
    int work;
    explicit Numbers(int work) : work(work) {}
    bool numbered() const override { return true; }
    void draw(unsigned fbo, int width, int height, uint32_t n) override {
        if (!program) {
            GL gl;
            QString error;
            program = Engine::buildProgram(&gl, true, Engine::screenVertexShader(), R"(
in vec2 v_uv; uniform vec2 u_low; uniform float u_high; uniform int u_work; out vec4 color;
void main() {
  float h = v_uv.x + v_uv.y;
  for (int i = 0; i < u_work; ++i) h = abs(sin(h * 1.7 + float(i))) + 0.01;
  color = vec4(u_low, u_high, 1.0) + min(h, 0.0);
})", &error);
            if (!program)
                qFatal("%s", qPrintable(error));
            GL::glGenVertexArrays(1, &vao);
        }
        GL::glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        GL::glViewport(0, 0, width, height);
        GL::glUseProgram(program);
        GL::glBindVertexArray(vao);
        GL::glUniform2f(GL::glGetUniformLocation(program, "u_low"), float(n & 255) / 255, float(n >> 8 & 255) / 255);
        GL::glUniform1f(GL::glGetUniformLocation(program, "u_high"), float(n >> 16 & 255) / 255);
        GL::glUniform1i(GL::glGetUniformLocation(program, "u_work"), work);
        GL::glDrawArrays(GL_TRIANGLES, 0, 3);
    }
};

CompiledPreset load(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("no %s", qPrintable(path));
    return presets::compile(QJsonDocument::fromJson(file.readAll()).object());
}

struct Shown : Content {
    QStringList paths;
    int limit; // frames, or 0
    QOffscreenSurface *surface;
    Engine engine;
    std::unique_ptr<ShaderWorker> worker;
    Analyzer analyzer;
    std::vector<float> chunk = std::vector<float>(1600);
    int frame = 0, at = 0, waited = 0;
    std::vector<CompiledPreset> presets; // the app compiles them on the window's thread
    QElapsedTimer sinceFrame, sinceChange;
    std::vector<double> between, engineMs, betweenAtChange, engineAtChange;

    Shown(QStringList paths, int limit, QOffscreenSurface *surface) : paths(paths), limit(limit), surface(surface) {
        for (const QString &path : this->paths)
            presets.push_back(load(path));
    }
    ~Shown() override {
        if (!limit) {
            printf("  between frames %s; at a change %s\n", qPrintable(percentiles(between)), qPrintable(percentiles(betweenAtChange)));
            printf("  in the engine  %s; at a change %s\n", qPrintable(percentiles(engineMs)), qPrintable(percentiles(engineAtChange)));
            std::sort(all.begin(), all.end(), [](const Times &a, const Times &b) { return a.frame > b.frame; });
            for (size_t i = 0; i < std::min<size_t>(all.size(), 6); ++i) {
                const Times &t = all[i];
                printf("  slow: %.0f ms, %.0f ms after a change: sync %.1f, sound %.1f, engine %.1f, flush %.1f, wait %.1f, rest %.1f\n", t.frame, t.since,
                       t.sync, t.sound, t.engine, t.flush, t.wait, t.frame - t.sync - t.sound - t.engine - t.flush - t.wait);
            }
            printf("  %d changes, %d frames waited for shaders, GL error %#x %s\n", at, waited, GL::glGetError(), qPrintable(engine.error()));
        }
    }
    void draw(unsigned fbo, int width, int height, uint32_t) override {
        // What has been noted since the last time here, with this frame's
        // sync, which has just been.
        now.frame = sinceFrame.isValid() ? sinceFrame.nsecsElapsed() / 1e6 : 0;
        if (frame > 30)
            all.push_back(now);
        now = {};
        if (!frame) {
            if (surface) {
                worker = std::make_unique<ShaderWorker>(surface);
                printf("  shader worker %s\n", worker->usable() ? "usable" : "NOT usable");
                engine.setProgramBuilder(worker.get());
            }
            engine.setPreset(presets[0], 0);
            sinceChange.start();
        } else if (!limit && sinceChange.elapsed() > 2000) {
            engine.setPreset(presets[size_t(++at % paths.size())], 0.8);
            sinceChange.start();
        }
        QElapsedTimer part;
        part.start();
        for (int j = 0; j < 800; ++j) { // as probe/bench.cpp has it
            const double t = (frame * 800 + j) / 48000.0, beat = std::fmod(t, .5);
            chunk[j * 2] = chunk[j * 2 + 1] = float(.6 * std::exp(-beat * 12) * std::sin(t * 6.2832 * 55) + .15 * std::sin(t * 6.2832 * 440) + .05 * std::sin(t * 6.2832 * 5000));
        }
        analyzer.push(chunk.data(), 800);
        const AudioFrame heard = analyzer.analyze(1.0 / 60);
        now.sound = part.nsecsElapsed() / 1e6;
        const bool change = sinceChange.elapsed() < 1000;
        if (frame > 30)
            (change ? betweenAtChange : between).push_back(sinceFrame.nsecsElapsed() / 1e6);
        sinceFrame.start();
        now.since = sinceChange.elapsed();
        waited += engine.building();
        QElapsedTimer clock;
        clock.start();
        engine.render(heard, 1.0 / 60, fbo, width, height);
        if (frame > 30)
            (change ? engineAtChange : engineMs).push_back(clock.nsecsElapsed() / 1e6);
        now.engine = clock.nsecsElapsed() / 1e6;
        ++frame;
    }
};

struct Slot {
    angle::Picture picture;
    QSGTexture *texture = nullptr;
    uint32_t number = 0;
    // How many of Qt's frames that read it the graphics card has yet to do.
    std::shared_ptr<std::atomic<int>> reading = std::make_shared<std::atomic<int>>(0);
};

class PictureNode : public QSGSimpleTextureNode {
public:
    PictureNode(QQuickWindow *window, std::unique_ptr<Content> content) : m_window(window), m_content(std::move(content)) {
        if (!m_context.create() || !m_context.makeCurrent(nullptr))
            qFatal("no ANGLE context");
        auto *rif = window->rendererInterface();
        id<MTLDevice> qt = (__bridge id<MTLDevice>)rif->getResource(window, QSGRendererInterface::DeviceResource);
        printf("  %s; Qt and ANGLE have %s Metal device; Qt draws on %s thread\n", GL::glGetString(GL_RENDERER),
               qt == angle::device() ? "the same" : "ANOTHER", QThread::currentThread() == qApp->thread() ? "the window's" : "its own");
        m_event = [qt newSharedEvent];
        QObject::connect(window, &QQuickWindow::beforeRendering, &m_here, [this] { draw(); }, Qt::DirectConnection);
        QObject::connect(window, &QQuickWindow::afterRendering, &m_here, [this] { read(); }, Qt::DirectConnection);
    }
    ~PictureNode() override {
        catchUp();
        m_context.makeCurrent(nullptr);
        m_content.reset();
        release();
    }

    // With the window's thread paused.
    void sync(const QSize &size, const QRectF &rect) {
        QElapsedTimer clock;
        clock.start();
        catchUp();
        m_context.makeCurrent(nullptr);
        QList<QSGTexture *> old;
        if (size != m_size) {
            for (Slot &slot : m_slots)
                old.append(slot.texture);
            for (Slot &slot : m_slots) {
                slot.picture.release();
                slot = {};
                if (!slot.picture.create(size.width(), size.height()))
                    qFatal("no shared picture");
                slot.texture = QNativeInterface::QSGMetalTexture::fromNative(slot.picture.metal, m_window, size);
            }
            resized += !m_size.isEmpty();
            m_size = size;
        }
        m_at = (m_at + 1) % 3;
        setTexture(m_slots[m_at].texture);
        qDeleteAll(old);
        // The engine draws with y up, as OpenGL does.
        setTextureCoordinatesTransform(MirrorVertically);
        setRect(rect);
        markDirty(DirtyMaterial);
        m_due = true;
        now.sync = clock.nsecsElapsed() / 1e6;
    }

private:
    void catchUp() {
        if (m_late.joinable())
            m_late.join();
    }
    id<MTLCommandBuffer> commands() {
        return (__bridge id<MTLCommandBuffer>)m_window->rendererInterface()->getResource(m_window, QSGRendererInterface::CommandListResource);
    }
    void draw() {
        if (!m_due)
            return;
        m_due = false;
        m_context.makeCurrent(nullptr);
        Slot &slot = m_slots[m_at];
        overrun += slot.reading->load() != 0;
        slot.number = ++m_number;
        if (late) {
            m_context.doneCurrent();
            m_late = std::thread([this, fbo = slot.picture.fbo] {
                QThread::msleep(40);
                m_context.makeCurrent(nullptr);
                m_content->draw(fbo, m_size.width(), m_size.height(), uint32_t(m_number));
                angle::signalWhenDrawn(m_event, m_number);
                m_context.doneCurrent();
            });
        } else {
            m_content->draw(slot.picture.fbo, m_size.width(), m_size.height(), slot.number);
        }
        if (order == Order::Finish) {
            GL::glFinish();
            return;
        }
        QElapsedTimer clock;
        clock.start();
        if (!late && !angle::signalWhenDrawn(m_event, m_number))
            qFatal("no signal");
        now.flush = take(clock);
        if (order == Order::NoWait)
            return;
        m_window->beginExternalCommands();
        [commands() encodeWaitForEvent:m_event value:m_number];
        m_window->endExternalCommands();
        now.wait = take(clock);
    }
    // In Qt's own frame, after it has drawn: what did it have to read?
    void read() {
        Slot &slot = m_slots[m_at];
        if (!slot.number)
            return;
        id<MTLCommandBuffer> buffer = commands();
        id<MTLTexture> texture = slot.picture.metal;
        const auto reading = slot.reading;
        ++*reading;
        id<MTLBuffer> pixels = nil;
        const uint32_t number = slot.number;
        if (m_content->numbered()) {
            pixels = [texture.device newBufferWithLength:1024 options:MTLResourceStorageModeShared];
            m_window->beginExternalCommands();
            id<MTLBlitCommandEncoder> copy = [buffer blitCommandEncoder];
            const NSUInteger w = texture.width - 1, h = texture.height - 1;
            const MTLOrigin from[] = {{0, 0, 0}, {w, 0, 0}, {w / 2, h / 2, 0}, {w, h, 0}};
            for (int i = 0; i < 4; ++i)
                [copy copyFromTexture:texture sourceSlice:0 sourceLevel:0 sourceOrigin:from[i] sourceSize:MTLSizeMake(1, 1, 1)
                             toBuffer:pixels destinationOffset:NSUInteger(i * 256) destinationBytesPerRow:256 destinationBytesPerImage:256];
            [copy endEncoding];
            m_window->endExternalCommands();
        }
        // Qt's command buffers don't keep what they use, so this does.
        [buffer addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (done.error)
                ++gpuErrors;
            if (pixels && texture) {
                const auto *bytes = static_cast<const uint8_t *>(pixels.contents);
                int wrong = 0;
                for (int i = 0; i < 4; ++i)
                    wrong += (bytes[i * 256] | bytes[i * 256 + 1] << 8 | bytes[i * 256 + 2] << 16) != int(number);
                ++checked;
                stale += wrong == 4;
                torn += wrong && wrong != 4;
            }
            --*reading;
        }];
    }
    void release() {
        for (Slot &slot : m_slots) {
            delete slot.texture;
            slot.picture.release();
            slot = {};
        }
    }

    QQuickWindow *m_window;
    AngleContext m_context;
    std::unique_ptr<Content> m_content;
    Slot m_slots[3];
    int m_at = 0;
    QSize m_size;
    id<MTLSharedEvent> m_event = nil;
    uint64_t m_number = 0;
    bool m_due = false;
    std::thread m_late;
    QObject m_here;
};

class PictureItem : public QQuickItem {
public:
    PictureItem(QQuickItem *parent, std::function<std::unique_ptr<Content>()> make) : QQuickItem(parent), m_make(make) {
        setFlag(ItemHasContents);
        connect(window(), &QQuickWindow::afterAnimating, this, &QQuickItem::update, Qt::QueuedConnection);
    }
    int frames = 0, limit = 0;

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override {
        const QSize size = (this->size() * window()->effectiveDevicePixelRatio()).toSize();
        auto *node = static_cast<PictureNode *>(old);
        if (size.isEmpty()) {
            delete node;
            return nullptr;
        }
        // Held still at the frame that was asked for.
        if (node && limit && frames >= limit)
            return node;
        ++frames;
        if (!node)
            node = new PictureNode(window(), m_make());
        node->sync(size, boundingRect());
        return node;
    }

private:
    std::function<std::unique_ptr<Content>()> m_make;
};

} // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Metal);
    QGuiApplication app(argc, argv);
    const QStringList arguments = app.arguments();
    const QString mode = arguments.value(1), how = arguments.value(2);
    const int number = arguments.value(3).toInt();
    if (mode == "check")
        order = how == "wait" ? Order::Wait : how == "finish" ? Order::Finish : Order::NoWait;
    late = qEnvironmentVariableIsSet("SPIKE_LATE");
    QOffscreenSurface surface;
    surface.create();
    const QStringList size = qEnvironmentVariable("SPIKE_SIZE", "1280x720").split('x');
    auto window = std::make_unique<QQuickWindow>();
    window->setColor(Qt::black);
    window->resize(size[0].toInt(), size[1].toInt());
    auto *item = new PictureItem(window->contentItem(), [&]() -> std::unique_ptr<Content> {
        if (mode == "check")
            return std::make_unique<Numbers>(number);
        return std::make_unique<Shown>(arguments.mid(4), mode == "grab" ? number : 0,
                                       mode == "show" && how == "worker" ? &surface : nullptr);
    });
    const auto fit = [&] { item->setSize(window->size()); };
    QObject::connect(window.get(), &QQuickWindow::widthChanged, item, fit);
    QObject::connect(window.get(), &QQuickWindow::heightChanged, item, fit);
    fit();
    QTimer resizing;
    if (qEnvironmentVariableIsSet("SPIKE_RESIZE")) {
        QObject::connect(&resizing, &QTimer::timeout, item, [&, i = 0]() mutable {
            ++i;
            window->resize(size[0].toInt() - i % 7 * 40, size[1].toInt() - i % 5 * 30);
        });
        resizing.start(50);
    }
    window->show();
    window->raise();
    window->requestActivate();
    QElapsedTimer clock;
    clock.start();
    int wrong = 0;
    if (mode == "grab") {
        item->limit = number;
        QTimer *wait = new QTimer(&app);
        QObject::connect(wait, &QTimer::timeout, item, [&] {
            if (item->frames < number && clock.elapsed() < 30000)
                return;
            const QImage image = window->grabWindow();
            printf("  %d frames, %d x %d\n", item->frames, image.width(), image.height());
            wrong = item->frames != number || !image.convertToFormat(QImage::Format_RGB32).save(how);
            app.quit();
        });
        wait->start(200);
    } else {
        // show <how> <seconds> <preset>...; check <how> <work> <seconds>
        QTimer::singleShot(1000 * (mode == "show" ? number : arguments.value(4).toInt()), &app, [&] { app.quit(); });
    }
    app.exec();
    const double seconds = clock.elapsed() / 1000.0;
    const int frames = item->frames;
    window.reset();
    printf("  %.1f frames a second; checked %d, stale %d, torn %d; drawn over while read %d; resized %d; GPU errors %d\n",
           frames / seconds, checked.load(), stale.load(), torn.load(), overrun.load(), resized.load(), gpuErrors.load());
    return wrong || gpuErrors || overrun || (order != Order::NoWait && (stale || torn));
}

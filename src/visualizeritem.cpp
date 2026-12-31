#include "visualizeritem.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QOffscreenSurface>
#include <memory>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <algorithm>
#include <vector>

#include "show.h"
#include "engine.h"
#include "shaderworker.h"
#include "tsan.h"

namespace {

Show *sharedShow = nullptr;
QOffscreenSurface *buildSurface = nullptr;

// The frame's sync, for ThreadSanitizer (see tsan.h). Qt pauses the GUI
// thread while the render thread runs synchronize(): the GUI thread hands
// over when it asks for the sync (QQuickWindow::afterAnimating, which Qt
// emits on the GUI thread just before asking), the render thread takes over
// at the start of synchronize() and hands back at its end, and the GUI
// thread takes back before the next event it handles, which is the first
// thing it can do once the sync has let it go.
//
// The token is the item, so each window's render thread hands over only to
// and from the GUI thread. One token for all would tell ThreadSanitizer that
// two windows' render threads wait for each other, which they never do, and
// hide a race between them. The list is the GUI thread's own, as that is
// the thread that takes them all back.
std::vector<VisualizerItem *> syncTokens;

class SyncTaker : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *, QEvent *) override {
        for (VisualizerItem *token : syncTokens)
            tsan::acquire(token);
        return false;
    }
};

class VisualizerRenderer : public QQuickFramebufferObject::Renderer {
public:
    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override {
        m_size = size;
        return new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::NoAttachment);
    }

    // Runs with the window's thread paused, so reading the Show is safe;
    // everything the frame needs is copied across here.
    void synchronize(QQuickFramebufferObject *item) override {
        auto *token = static_cast<VisualizerItem *>(item);
        tsan::acquire(token);
        sync(item);
        tsan::release(token);
    }

    void sync(QQuickFramebufferObject *item) {
        Show *show = sharedShow;
        if (!show)
            return;
        if (show->compiledRevision() != m_presetRevision) {
            m_presetRevision = show->compiledRevision();
            m_engine.setPreset(show->compiled(), show->pendingBlend());
        }
        if (show->themeRevision() != m_themeRevision) {
            m_themeRevision = show->themeRevision();
            m_engine.setTheme(show->themeColors());
        }
        if (show->effectivePalette() != m_palette) {
            m_palette = show->effectivePalette();
            m_engine.setPaletteOverride(m_palette);
        }
        m_engine.setTransitionStyle(show->transitionIndex());
        if (show->visitorRate() != m_visitorRate) {
            m_visitorRate = show->visitorRate();
            m_engine.setVisitors(show->visitorPool(), m_visitorRate);
        }
        if (show->titleRevision() != m_titleRevision) {
            m_titleRevision = show->titleRevision();
            m_engine.showText(show->titleImage());
        }
        const Settings &settings = show->settings();
        m_engine.setGlass(settings.glass() && !show->glassHeld());
        m_engine.setGlassOpacity(settings.glassOpacity());
        m_engine.setQuality(settings.quality());
        m_engine.setMaxLines(settings.maxLines());
        m_engine.setProgress(show->progress());
        // A shader the driver rejects is reported like any other problem.
        // This runs on the render thread, so both are handed over rather
        // than called: their signals reach QML.
        if (m_engine.error() != m_reportedError) {
            m_reportedError = m_engine.error();
            QMetaObject::invokeMethod(show, [show, error = m_reportedError] { show->setEngineError(error); },
                                      Qt::QueuedConnection);
        }
        if (m_statsDue) {
            m_statsDue = false;
            auto *visualizer = static_cast<VisualizerItem *>(item);
            QMetaObject::invokeMethod(visualizer, [visualizer, stats = m_stats] { visualizer->setStats(stats); },
                                      Qt::QueuedConnection);
        }
    }

    void render() override {
        // The first time through, with the drawing context current: set up
        // the thread that gets the next preset's shaders ready.
        if (!m_workerTried) {
            m_workerTried = true;
            if (buildSurface) {
                m_worker = std::make_unique<ShaderWorker>(buildSurface);
                if (m_worker->usable())
                    m_engine.setProgramBuilder(m_worker.get());
                else
                    m_worker.reset();
            }
        }
        // NVIDIA's driver on Windows may hold this thread until the monitor
        // has taken a frame, at the first call that needs an answer. Asking
        // here lets it wait now: before the music is read, so the picture
        // isn't drawn from older sound, and outside the engine's time below,
        // which would read a whole refresh for every preset.
        QOpenGLContext::currentContext()->functions()->glGetError();
        // From one wait's end to the next, so that the step a frame moves by
        // doesn't take in how long the work before the wait happened to run.
        const double dt = m_clock.isValid() ? m_clock.nsecsElapsed() / 1e9 : 1.0 / 60;
        m_clock.start();
        // The music as it stands, analysed here rather than in synchronize(),
        // so the window's thread isn't held for it. The Show, and with it
        // what it hears, outlives the window and so this thread. A copy, as
        // another window's thread may make the next analysis meanwhile.
        const AudioFrame audio = sharedShow ? sharedShow->audio().analyze() : AudioFrame();
        // The time the engine takes to hand a frame to the graphics card;
        // the card's own work runs on after it.
        QElapsedTimer engineClock;
        engineClock.start();
        m_engine.render(audio, dt, framebufferObject()->handle(), m_size.width(), m_size.height());
        m_engineSeconds += engineClock.nsecsElapsed() / 1e9;
        QQuickOpenGLUtils::resetOpenGLState();

        if (m_stats.graphics.isEmpty()) {
            QOpenGLFunctions *gl = QOpenGLContext::currentContext()->functions();
            m_stats.graphics = QString::fromLatin1(reinterpret_cast<const char *>(gl->glGetString(GL_RENDERER)));
            m_glVersion = QString::fromLatin1(reinterpret_cast<const char *>(gl->glGetString(GL_VERSION)));
        }

        // Out of sight nothing is drawn, so a second or more since the last
        // frame is time spent hidden: the figures start over after it.
        if (dt >= 1) {
            m_engineSeconds = m_elapsed = m_worst = 0;
            m_frames = 0;
            return;
        }
        ++m_frames;
        m_elapsed += dt;
        m_worst = qMax(m_worst, dt);
        if (m_elapsed >= 0.5) {
            m_stats.fps = m_frames / m_elapsed;
            m_stats.frameMs = 1000 * m_elapsed / m_frames;
            m_stats.worstMs = 1000 * m_worst;
            m_stats.width = m_size.width();
            m_stats.height = m_size.height();
            m_stats.pictureWidth = m_engine.pictureWidth();
            m_stats.pictureHeight = m_engine.pictureHeight();
            m_stats.blending = m_engine.changing();
            m_stats.visitors = m_engine.visitorCount();
            const auto [paired, arriving] = m_engine.pairedLayers();
            m_stats.details = QVariantMap{{"engineMs", 1000 * m_engineSeconds / m_frames},
                                          {"vertices", m_engine.vertexCount()},
                                          {"particles", m_engine.particleCount()},
                                          {"building", m_engine.building()},
                                          {"changeProgress", m_engine.changeProgress()},
                                          {"changePattern", m_engine.changePattern()},
                                          {"layersPaired", paired},
                                          {"layersArriving", arriving},
                                          {"visitorNames", m_engine.visitorNames()},
                                          {"live", m_engine.liveSettings()},
                                          {"passes", m_engine.passes()},
                                          {"bufferBytes", m_engine.bufferBytes()},
                                          {"wide", m_engine.wideBuffers()},
                                          {"glVersion", m_glVersion}};
            m_engineSeconds = 0;
            m_frames = 0;
            m_elapsed = 0;
            m_worst = 0;
            m_statsDue = true;
        }
    }

private:
    // The worker goes first and the engine last. That is safe: the engine
    // asks nothing of the worker while it is taken down, and the programs
    // the worker built stay in the drawing context, which they share.
    Engine m_engine;
    std::unique_ptr<ShaderWorker> m_worker;
    bool m_workerTried = false;
    QSize m_size;
    QElapsedTimer m_clock;
    int m_presetRevision = -1, m_themeRevision = -1, m_titleRevision = 0;
    double m_visitorRate = -1;
    QString m_palette, m_reportedError;
    VisualizerItem::Stats m_stats;
    int m_frames = 0;
    double m_elapsed = 0, m_worst = 0, m_engineSeconds = 0;
    QString m_glVersion;
    bool m_statsDue = false;
};

} // namespace

VisualizerItem::VisualizerItem(QQuickItem *parent) : QQuickFramebufferObject(parent) {
    // The engine draws with y up, as OpenGL does.
    setMirrorVertically(true);
    // This is an animation that never settles, so every frame asks for the
    // next. It has to be the item that asks: only an update of the item
    // makes Qt Quick call the renderer's synchronize(), which is where the
    // music, the preset and the settings cross over to the render thread. A
    // renderer that re-arms itself keeps drawing, but with what it was given
    // on the first frame.
    //
    // The update is queued until the frame has been synchronized. Asked for
    // at once, it does nothing when the item is already waiting for this
    // frame, as it is after a resize (a panel opening or closing), and then
    // nothing asks for the next frame and the picture stands still. After
    // the sync the item is never waiting, so the update always asks.
    //
    // Made with a parent that is in a window already, as the desktop modes
    // make it, the item was given its window before this could listen for
    // one, so it is asked for here too.
    const auto follow = [this](QQuickWindow *window) {
        if (!window)
            return;
        connect(window, &QQuickWindow::afterAnimating, this, &QQuickItem::update,
                Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));
        if (tsan::annotating)
            connect(window, &QQuickWindow::afterAnimating, this, [this] { tsan::release(this); },
                    Qt::DirectConnection);
    };
    connect(this, &QQuickItem::windowChanged, this, follow);
    follow(window());
    if (tsan::annotating)
        syncTokens.push_back(this);
    static bool taking = false;
    if (tsan::annotating && !taking && QCoreApplication::instance()) {
        taking = true;
        QCoreApplication::instance()->installEventFilter(new SyncTaker(QCoreApplication::instance()));
    }
}

VisualizerItem::~VisualizerItem() {
    if (tsan::annotating)
        syncTokens.erase(std::remove(syncTokens.begin(), syncTokens.end(), this), syncTokens.end());
}

QQuickFramebufferObject::Renderer *VisualizerItem::createRenderer() const { return new VisualizerRenderer; }

void VisualizerItem::setStats(const Stats &stats) {
    m_stats = stats;
    emit statsChanged();
}

void VisualizerItem::setShow(Show *show) { sharedShow = show; }
void VisualizerItem::setBuildSurface(QOffscreenSurface *surface) { buildSurface = surface; }

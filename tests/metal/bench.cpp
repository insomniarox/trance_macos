// Draws presets with a sound that is always the same, at fixed time steps, to
// PNGs, and says what a frame cost:
//   bench <folder for the pictures> <width> <height> <frames> <preset.json>...
// Which OpenGL that is, the headers decide (see CMakeLists.txt). A preset
// that draws lots in its code takes them from one generator, so pictures to
// compare are drawn one preset to a run.
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <vector>

#include "audio.h"
#include "engine.h"
#include "preset.h"

// What this thread has worked, in ms, without its waits.
static double worked() {
    timespec now;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return double(now.tv_sec) * 1e3 + double(now.tv_nsec) / 1e6;
}

static double middle(std::vector<double> all) {
    if (all.empty())
        return 0;
    std::nth_element(all.begin(), all.begin() + long(all.size() / 2), all.end());
    return all[all.size() / 2];
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 6)
        return 2;
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext context;
    context.setFormat(format);
    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    if (!context.create() || !context.makeCurrent(&surface))
        return 1;
    QOpenGLFunctions *gl = context.functions();
    const QString folder = argv[1];
    const int width = atoi(argv[2]), height = atoi(argv[3]), frames = atoi(argv[4]);
    if (argc > 6)
        printf("%s | %s | %d x %d\n", gl->glGetString(GL_RENDERER), gl->glGetString(GL_VERSION), width, height);
    int failed = 0;
    for (int i = 5; i < argc; ++i) {
        QFile file(argv[i]);
        if (!file.open(QIODevice::ReadOnly))
            return 1;
        const CompiledPreset preset = presets::compile(QJsonDocument::fromJson(file.readAll()).object());
        const QFileInfo info(argv[i]);
        const QString name = (info.path().endsWith("visitors") ? "visitor-" : "") + info.completeBaseName();
        QOpenGLFramebufferObject target(width, height);
        Engine engine;
        Analyzer analyzer;
        engine.setPreset(preset, 0);
        // All of a frame until the card is done with it, the engine's call
        // alone, and what the thread worked for the frame.
        std::vector<double> whole, call, work;
        double first = 0;
        std::vector<float> chunk(1600);
#ifdef COUNTS_WORK
        MetalContext::Work before;
#endif
        QElapsedTimer all;
        all.start();
        for (int k = 0; k < frames && all.elapsed() < 30000; ++k) {
            for (int j = 0; j < 800; ++j) {
                const double t = (k * 800 + j) / 48000.0, beat = std::fmod(t, .5);
                chunk[size_t(j * 2)] = chunk[size_t(j * 2 + 1)] =
                    float(.6 * std::exp(-beat * 12) * std::sin(t * 6.2832 * 55) + .15 * std::sin(t * 6.2832 * 440) +
                          .05 * std::sin(t * 6.2832 * 5000));
            }
            analyzer.push(chunk.data(), 800);
            const AudioFrame heard = analyzer.analyze(1.0 / 60);
            const double from = worked();
            QElapsedTimer clock;
            clock.start();
            engine.render(heard, 1.0 / 60, target.handle(), width, height);
            const double called = double(clock.nsecsElapsed()) / 1e6;
            gl->glFinish();
            const double done = double(clock.nsecsElapsed()) / 1e6, busy = worked() - from;
            if (k == 0) {
                first = done;
#ifdef COUNTS_WORK
                before = context.work();
#endif
                continue;
            }
            whole.push_back(done);
            call.push_back(called);
            work.push_back(busy);
        }
        const unsigned wrong = gl->glGetError();
        failed += wrong || !engine.error().isEmpty();
        printf("%-28s first %8.2f whole %7.2f call %6.3f work %6.3f", qPrintable(name), first, middle(whole),
               middle(call), middle(work));
#ifdef COUNTS_WORK
        const MetalContext::Work after = context.work();
        const double drawn = double(std::max<size_t>(1, whole.size()));
        printf(" card %7.2f passes %.1f draws %.1f late pipelines %d", (after.cardMs - before.cardMs) / drawn,
               (after.passes - before.passes) / drawn, (after.draws - before.draws) / drawn,
               after.pipelines - before.pipelines);
#endif
        printf(" error %#x %s\n", wrong, qPrintable(engine.error()));
        if (folder != "-" && !target.toImage().convertToFormat(QImage::Format_RGB32).save(folder + "/" + name + ".png"))
            return 1;
    }
    return failed ? 1 : 0;
}

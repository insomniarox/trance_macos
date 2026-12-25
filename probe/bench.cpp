// PROBE: the engine as it is, drawn by Qt's OpenGL or, built with ANGLE,
// by Metal through ANGLE. bench <out folder> <w> <h> <frames> <preset.json>...
#ifdef ANGLE
#include <dlfcn.h>
#else
#include <QOffscreenSurface>
#include <QSurfaceFormat>
#endif
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <vector>

#include "audio.h"
#include "engine.h"
#include "preset.h"

#ifdef ANGLE
static void *gles, *egl;
void *angleFunction(const char *name) {
    static const auto ask = reinterpret_cast<void *(*)(const char *)>(dlsym(egl, "eglGetProcAddress"));
    void *f = dlsym(gles, name);
    if (!f) f = ask(name);
    if (!f) qFatal("ANGLE has no %s", name);
    return f;
}
bool QOpenGLContext::hasExtension(const QByteArray &name) const {
    return QByteArray(reinterpret_cast<const char *>(QOpenGLExtraFunctions::glGetString(GL_EXTENSIONS))).split(' ').contains(name);
}
template <class F> static F eglFn(const char *name) {
    void *f = dlsym(egl, name);
    return reinterpret_cast<F>(f ? f : reinterpret_cast<void *(*)(const char *)>(dlsym(egl, "eglGetProcAddress"))(name));
}
static bool context() {
    const QByteArray folder = qgetenv("ANGLE_LIBS");
#ifdef __APPLE__
    const char *end = ".dylib"; const intptr_t type = 0x3489; // METAL
#else
    const char *end = ".so"; const intptr_t type = 0x3450; // VULKAN
#endif
    gles = dlopen(folder + "/libGLESv2" + end, RTLD_NOW | RTLD_LOCAL);
    egl = dlopen(folder + "/libEGL" + end, RTLD_NOW | RTLD_LOCAL);
    if (!gles || !egl) { printf("%s\n", dlerror()); return false; }
    const intptr_t with[] = {0x3203, type, 0x3038}; // EGL_PLATFORM_ANGLE_TYPE_ANGLE
    void *display = eglFn<void *(*)(unsigned, void *, const intptr_t *)>("eglGetPlatformDisplay")(0x3202, nullptr, with);
    int a, b;
    if (!eglFn<unsigned (*)(void *, int *, int *)>("eglInitialize")(display, &a, &b)) { printf("no eglInitialize\n"); return false; }
    eglFn<unsigned (*)(unsigned)>("eglBindAPI")(0x30A0);
    const int want[] = {0x3040, 0x40, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3033, 1, 0x3038}; // ES3, RGBA8, pbuffer
    void *config = nullptr; int n = 0;
    eglFn<unsigned (*)(void *, const int *, void **, int, int *)>("eglChooseConfig")(display, want, &config, 1, &n);
    const int version[] = {0x3098, 3, 0x3038}, size[] = {0x3057, 16, 0x3056, 16, 0x3038};
    void *c = eglFn<void *(*)(void *, void *, void *, const int *)>("eglCreateContext")(display, config, nullptr, version);
    void *s = eglFn<void *(*)(void *, void *, const int *)>("eglCreatePbufferSurface")(display, config, size);
    return eglFn<unsigned (*)(void *, void *, void *, void *)>("eglMakeCurrent")(display, s, s, c);
}
#endif

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
#ifdef ANGLE
    if (!context()) return 1;
    QOpenGLExtraFunctions functions, *gl = &functions;
#else
    QSurfaceFormat format; format.setVersion(3, 3); format.setProfile(QSurfaceFormat::CoreProfile);
    QOpenGLContext own; own.setFormat(format);
    QOffscreenSurface surface; surface.setFormat(format); surface.create();
    if (!own.create() || !own.makeCurrent(&surface)) return 1;
    QOpenGLExtraFunctions *gl = own.extraFunctions();
#endif
    printf("%s | %s\n", gl->glGetString(GL_RENDERER), gl->glGetString(GL_VERSION));
    const QString out = argv[1];
    const int w = atoi(argv[2]), h = atoi(argv[3]), frames = atoi(argv[4]);
    unsigned texture, fbo;
    gl->glGenTextures(1, &texture); gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glGenFramebuffers(1, &fbo); gl->glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    for (int i = 5; i < argc; ++i) {
        QFile file(argv[i]);
        if (!file.open(QIODevice::ReadOnly)) return 1;
        const CompiledPreset preset = presets::compile(QJsonDocument::fromJson(file.readAll()).object());
        Engine engine; Analyzer analyzer;
        engine.setPreset(preset, 0);
        std::vector<double> times; double first = 0;
        std::vector<float> chunk(1600);
        QElapsedTimer all; all.start();
        for (int k = 0; k < frames && all.elapsed() < 30000; ++k) {
            for (int j = 0; j < 800; ++j) {
                const double t = (k * 800 + j) / 48000.0, beat = std::fmod(t, .5);
                const float v = float(.6 * std::exp(-beat * 12) * std::sin(t * 6.2832 * 55) + .15 * std::sin(t * 6.2832 * 440) + .05 * std::sin(t * 6.2832 * 5000));
                chunk[j * 2] = chunk[j * 2 + 1] = v;
            }
            analyzer.push(chunk.data(), 800);
            const AudioFrame heard = analyzer.analyze(1.0 / 60);
            QElapsedTimer clock; clock.start();
            engine.render(heard, 1.0 / 60, fbo, w, h);
            gl->glFinish();
            (k ? times.emplace_back() : first) = clock.nsecsElapsed() / 1e6;
        }
        std::sort(times.begin(), times.end());
        QImage image(w, h, QImage::Format_RGBA8888);
        gl->glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
        gl->glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
        const QString name = QFileInfo(argv[i]).completeBaseName();
        image.mirrored().convertToFormat(QImage::Format_RGB32).save(out + "/" + name + ".png");
        const unsigned wrong = gl->glGetError();
        printf("%-24s first %8.2f ms, middle %7.2f ms, slowest %7.2f ms, %zu frames, GL error %#x %s\n", qPrintable(name), first,
               times.empty() ? 0 : times[times.size() / 2], times.empty() ? 0 : times.back(), times.size() + 1, wrong, qPrintable(engine.error()));
    }
}

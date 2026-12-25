#include "angle.h"

#include <QCoreApplication>
#include <QFile>
#include <QList>
#include <QtDebug>
#include <dlfcn.h>

// From EGL's headers and ANGLE's, which neither Qt nor macOS brings.
namespace {

constexpr int EglNone = 0x3038, EglHeight = 0x3056, EglWidth = 0x3057, EglContextVersion = 0x3098;
constexpr int EglRenderableType = 0x3040, EglOpenGlEs3 = 0x40, EglSurfaceType = 0x3033, EglPbuffer = 1;
constexpr int EglRed = 0x3024, EglGreen = 0x3023, EglBlue = 0x3022, EglAlpha = 0x3021;
constexpr unsigned EglOpenGlEsApi = 0x30A0, EglPlatformAngle = 0x3202;
constexpr intptr_t EglPlatformAngleType = 0x3203;
#ifdef Q_OS_MACOS
constexpr intptr_t AngleDrawsWith = 0x3489; // Metal
const char *const LibraryEnding = ".dylib";
#else
constexpr intptr_t AngleDrawsWith = 0x3450; // Vulkan
const char *const LibraryEnding = ".so";
#endif

void *gles = nullptr, *egl = nullptr, *shownOn = nullptr, *config = nullptr;
thread_local AngleContext *current = nullptr;

template <class F> F eglFunction(const char *name) { return reinterpret_cast<F>(angle::function(name)); }

// In the app's bundle, or where the build put them.
QString libraries() {
    const QString bundled = QCoreApplication::applicationDirPath() + "/../Frameworks";
    return QFile::exists(bundled + "/libGLESv2" + LibraryEnding) ? bundled : QString(TRANCE_ANGLE_LIBRARIES);
}

bool start() {
    static const bool started = [] {
        const QString folder = libraries();
        const auto open = [&](const char *name) {
            void *library = dlopen(QFile::encodeName(folder + name + LibraryEnding).constData(), RTLD_NOW | RTLD_LOCAL);
            if (!library)
                qWarning("ANGLE can't be loaded: %s", dlerror());
            return library;
        };
        gles = open("/libGLESv2");
        egl = open("/libEGL");
        if (!gles || !egl)
            return false;
        const intptr_t with[] = {EglPlatformAngleType, AngleDrawsWith, EglNone};
        shownOn = eglFunction<void *(*)(unsigned, void *, const intptr_t *)>("eglGetPlatformDisplay")(
            EglPlatformAngle, nullptr, with);
        int major = 0, minor = 0, found = 0;
        const int wanted[] = {EglRenderableType, EglOpenGlEs3, EglSurfaceType, EglPbuffer, EglRed, 8,
                              EglGreen, 8, EglBlue, 8, EglAlpha, 8, EglNone};
        if (!shownOn || !eglFunction<unsigned (*)(void *, int *, int *)>("eglInitialize")(shownOn, &major, &minor) ||
            !eglFunction<unsigned (*)(void *, const int *, void **, int, int *)>("eglChooseConfig")(
                shownOn, wanted, &config, 1, &found) || !found) {
            qWarning("ANGLE finds nothing to draw with");
            return false;
        }
        return true;
    }();
    return started;
}

} // namespace

void *angle::function(const char *name) {
    void *found = dlsym(egl, name);
    if (!found)
        found = dlsym(gles, name);
    if (!found)
        found = reinterpret_cast<void *(*)(const char *)>(dlsym(egl, "eglGetProcAddress"))(name);
    if (!found)
        qFatal("ANGLE has no %s", name);
    return found;
}

void *angle::display() { return start() ? shownOn : nullptr; }

// ----------------------------------------------------------------- contexts

AngleContext *AngleContext::currentContext() { return current; }

bool AngleContext::create() {
    if (!start())
        return false;
    eglFunction<unsigned (*)(unsigned)>("eglBindAPI")(EglOpenGlEsApi);
    const int version[] = {EglContextVersion, 3, EglNone}, size[] = {EglWidth, 16, EglHeight, 16, EglNone};
    m_context = eglFunction<void *(*)(void *, void *, void *, const int *)>("eglCreateContext")(
        shownOn, config, m_share ? m_share->m_context : nullptr, version);
    m_surface = eglFunction<void *(*)(void *, void *, const int *)>("eglCreatePbufferSurface")(shownOn, config, size);
    return m_context && m_surface;
}

AngleContext::~AngleContext() {
    if (current == this)
        doneCurrent();
    if (m_surface)
        eglFunction<unsigned (*)(void *, void *)>("eglDestroySurface")(shownOn, m_surface);
    if (m_context)
        eglFunction<unsigned (*)(void *, void *)>("eglDestroyContext")(shownOn, m_context);
}

bool AngleContext::makeCurrent(const void *) {
    if (current == this)
        return true;
    if (!m_context || !eglFunction<unsigned (*)(void *, void *, void *, void *)>("eglMakeCurrent")(
                          shownOn, m_surface, m_surface, m_context))
        return false;
    current = this;
    return true;
}

void AngleContext::doneCurrent() {
    eglFunction<unsigned (*)(void *, void *, void *, void *)>("eglMakeCurrent")(shownOn, nullptr, nullptr, nullptr);
    current = nullptr;
}

bool AngleContext::hasExtension(const QByteArray &name) const {
    const QByteArray all(reinterpret_cast<const char *>(AngleFunctions::glGetString(GL_EXTENSIONS)));
    return all.split(' ').contains(name);
}

// ------------------------------------------------------------- framebuffers

AngleFramebuffer::AngleFramebuffer(const QSize &size, Attachment) : m_size(size) {
    using GL = AngleFunctions;
    int before = 0;
    GL::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    GL::glGenTextures(1, &m_texture);
    GL::glBindTexture(GL_TEXTURE_2D, m_texture);
    GL::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.width(), size.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    for (const unsigned filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
        GL::glTexParameteri(GL_TEXTURE_2D, filter, GL_NEAREST);
    for (const unsigned edge : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T})
        GL::glTexParameteri(GL_TEXTURE_2D, edge, GL_CLAMP_TO_EDGE);
    GL::glBindTexture(GL_TEXTURE_2D, 0);
    GL::glGenFramebuffers(1, &m_framebuffer);
    GL::glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    GL::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texture, 0);
    GL::glBindFramebuffer(GL_FRAMEBUFFER, unsigned(before));
}

AngleFramebuffer::~AngleFramebuffer() {
    AngleFunctions::glDeleteFramebuffers(1, &m_framebuffer);
    AngleFunctions::glDeleteTextures(1, &m_texture);
}

QImage AngleFramebuffer::toImage() const {
    using GL = AngleFunctions;
    int before = 0;
    GL::glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
    GL::glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
    QImage image(m_size, QImage::Format_RGBA8888_Premultiplied);
    GL::glReadPixels(0, 0, m_size.width(), m_size.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    GL::glBindFramebuffer(GL_FRAMEBUFFER, unsigned(before));
    // OpenGL's first row is the lowest. The format is the one Qt's has.
    return image.flipped(Qt::Vertical).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

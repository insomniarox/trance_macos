#include "angle.h"

#include <QList>
#include <QOpenGLContext>
#include <QThread>
#include <dlfcn.h>
#include <vector>

namespace {

void *gles, *egl, *display, *config;
thread_local AngleContext *current;

template <class F> F fn(const char *name) {
    void *f = dlsym(egl, name);
    if (!f)
        f = reinterpret_cast<void *(*)(const char *)>(dlsym(egl, "eglGetProcAddress"))(name);
    if (!f)
        qFatal("ANGLE has no %s", name);
    return reinterpret_cast<F>(f);
}

bool start() {
    static const bool ok = [] {
        const QByteArray folder = qgetenv("ANGLE_LIBS");
        gles = dlopen(folder + "/libGLESv2.dylib", RTLD_NOW | RTLD_LOCAL);
        egl = dlopen(folder + "/libEGL.dylib", RTLD_NOW | RTLD_LOCAL);
        if (!gles || !egl) {
            printf("%s\n", dlerror());
            return false;
        }
        const intptr_t with[] = {0x3203, 0x3489, 0x3038}; // ANGLE's type: Metal
        display = fn<void *(*)(unsigned, void *, const intptr_t *)>("eglGetPlatformDisplay")(0x3202, nullptr, with);
        int major, minor;
        if (!fn<unsigned (*)(void *, int *, int *)>("eglInitialize")(display, &major, &minor))
            return false;
        const int want[] = {0x3040, 0x40, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3033, 1, 0x3038}; // ES 3, RGBA8, pbuffer
        int n = 0;
        fn<unsigned (*)(void *, const int *, void **, int, int *)>("eglChooseConfig")(display, want, &config, 1, &n);
        return n == 1;
    }();
    return ok;
}

} // namespace

void *angleFunction(const char *name) {
    void *f = dlsym(gles, name);
    return f ? f : fn<void *>(name);
}

bool angleAsksFirst() {
    static const bool asks = !qEnvironmentVariableIsSet("SPIKE_NOPOLL");
    return asks;
}

static thread_local std::vector<unsigned> linked;
void angleLinked(unsigned program) {
    static const bool warms = !qEnvironmentVariableIsSet("SPIKE_NOWARM");
    if (warms && current && current->shareContext())
        linked.push_back(program);
}
void angleWarmUp() {
    if (linked.empty())
        return;
    using F = AngleFunctions;
    // The kinds of picture a preset's shaders draw to: half-float and 8 bits.
    static thread_local unsigned vao = 0, textures[2], fbos[2];
    if (!vao) {
        F::glGenVertexArrays(1, &vao);
        F::glGenTextures(2, textures);
        F::glGenFramebuffers(2, fbos);
        for (int i = 0; i < 2; ++i) {
            F::glBindTexture(GL_TEXTURE_2D, textures[i]);
            if (i)
                F::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            else
                F::glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 4, 4, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
            F::glBindFramebuffer(GL_FRAMEBUFFER, fbos[i]);
            F::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[i], 0);
        }
        F::glBindTexture(GL_TEXTURE_2D, 0);
    }
    F::glBindVertexArray(vao);
    F::glViewport(0, 0, 4, 4);
    for (const unsigned program : linked) {
        GLint ok = 0;
        F::glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
            continue;
        F::glUseProgram(program);
        for (const unsigned fbo : fbos) {
            F::glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            F::glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
    F::glUseProgram(0);
    linked.clear();
}
void angleNaps() { QThread::usleep(500); }

AngleContext *AngleContext::currentContext() { return current; }

bool AngleContext::create() {
    if (!start())
        return false;
    fn<unsigned (*)(unsigned)>("eglBindAPI")(0x30A0); // OpenGL ES, which each thread has to say
    const int version[] = {0x3098, 3, 0x3038}, size[] = {0x3057, 16, 0x3056, 16, 0x3038};
    m_context = fn<void *(*)(void *, void *, void *, const int *)>("eglCreateContext")(
        display, config, m_share ? m_share->m_context : nullptr, version);
    m_surface = fn<void *(*)(void *, void *, const int *)>("eglCreatePbufferSurface")(display, config, size);
    return m_context && m_surface;
}

AngleContext::~AngleContext() {
    if (current == this)
        doneCurrent();
    if (m_surface)
        fn<unsigned (*)(void *, void *)>("eglDestroySurface")(display, m_surface);
    if (m_context)
        fn<unsigned (*)(void *, void *)>("eglDestroyContext")(display, m_context);
}

bool AngleContext::makeCurrent(const void *) {
    if (current == this)
        return true;
    static const auto make = fn<unsigned (*)(void *, void *, void *, void *)>("eglMakeCurrent");
    if (!make(display, m_surface, m_surface, m_context))
        return false;
    current = this;
    return true;
}

void AngleContext::doneCurrent() {
    fn<unsigned (*)(void *, void *, void *, void *)>("eglMakeCurrent")(display, nullptr, nullptr, nullptr);
    current = nullptr;
}

bool AngleContext::hasExtension(const QByteArray &name) const {
    return QByteArray(reinterpret_cast<const char *>(AngleFunctions::glGetString(GL_EXTENSIONS))).split(' ').contains(name);
}

namespace angle {

QByteArray extensions() {
    return start() ? QByteArray(fn<const char *(*)(void *, int)>("eglQueryString")(display, 0x3055)) : QByteArray();
}

id<MTLDevice> device() {
    if (!start())
        return nil;
    intptr_t of = 0, metal = 0;
    if (!fn<unsigned (*)(void *, int, intptr_t *)>("eglQueryDisplayAttribEXT")(display, 0x322C, &of) ||
        !fn<unsigned (*)(void *, int, intptr_t *)>("eglQueryDeviceAttribEXT")(reinterpret_cast<void *>(of), 0x34A6, &metal))
        return nil;
    return (__bridge id<MTLDevice>)reinterpret_cast<void *>(metal);
}

bool Picture::create(int width, int height) {
    MTLTextureDescriptor *what = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                    width:NSUInteger(width)
                                                                                   height:NSUInteger(height)
                                                                                mipmapped:NO];
    what.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    what.storageMode = MTLStorageModePrivate;
    metal = [device() newTextureWithDescriptor:what];
    if (!metal)
        return false;
    const int none[] = {0x3038};
    image = fn<void *(*)(void *, void *, unsigned, void *, const int *)>("eglCreateImageKHR")(
        display, nullptr, 0x34A7, (__bridge void *)metal, none);
    if (!image) {
        printf("no image: EGL error %#x\n", fn<int (*)()>("eglGetError")());
        return false;
    }
    using F = AngleFunctions;
    F::glGenTextures(1, &texture);
    F::glBindTexture(GL_TEXTURE_2D, texture);
    reinterpret_cast<void (*)(unsigned, void *)>(angleFunction("glEGLImageTargetTexture2DOES"))(GL_TEXTURE_2D, image);
    F::glGenFramebuffers(1, &fbo);
    F::glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    F::glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const unsigned state = F::glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (state != GL_FRAMEBUFFER_COMPLETE)
        printf("framebuffer %#x\n", state);
    return state == GL_FRAMEBUFFER_COMPLETE;
}

void Picture::release() {
    using F = AngleFunctions;
    if (fbo)
        F::glDeleteFramebuffers(1, &fbo);
    if (texture)
        F::glDeleteTextures(1, &texture);
    if (image)
        fn<unsigned (*)(void *, void *)>("eglDestroyImageKHR")(display, image);
    *this = {};
}

bool signalWhenDrawn(id<MTLSharedEvent> event, uint64_t value) {
    static const auto create = fn<void *(*)(void *, unsigned, const intptr_t *)>("eglCreateSync");
    static const auto destroy = fn<unsigned (*)(void *, void *)>("eglDestroySync");
    const intptr_t what[] = {0x34D9, reinterpret_cast<intptr_t>((__bridge void *)event), 0x34DA,
                             intptr_t(value & 0xFFFFFFFF), 0x34DB, intptr_t(value >> 32), 0x3038};
    void *sync = create(display, 0x34D8, what);
    AngleFunctions::glFlush();
    if (!sync)
        return false;
    destroy(display, sync);
    return true;
}

} // namespace angle

#pragma once
// OpenGL ES through ANGLE, which draws it with Metal, behind the names of
// Qt's own classes for OpenGL. The files beside this one that are named as
// Qt's headers are found before them, so the engine and what hosts it are
// the same source as on Linux and Windows, where these are Qt's. They have
// what Trance uses of each class, and no more.
//
// Not Qt's own classes, because Qt draws the window with Metal here: Apple's
// OpenGL is old, deprecated, and would have the engine draw on the window's
// thread.
#define GL_GLEXT_PROTOTYPES
#include <QtGui/qopengl.h>
#ifdef Q_OS_LINUX
#include <GL/glext.h>
#endif
#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QSurfaceFormat>

class QThread;

namespace angle {
// A function of ANGLE's by its name, of OpenGL ES or EGL. It must be there.
void *function(const char *name);
void *display();
}

// Each function is looked up once, the first time it is called.
class AngleFunctions {
public:
    void initializeOpenGLFunctions() {}
#define ANGLE_FN(name) \
    template <class... A> static auto name(A... a) { \
        static const auto f = reinterpret_cast<decltype(&::name)>(angle::function(#name)); \
        return f(a...); \
    }
    ANGLE_FN(glActiveTexture)
    ANGLE_FN(glAttachShader)
    ANGLE_FN(glBindBuffer)
    ANGLE_FN(glBindFramebuffer)
    ANGLE_FN(glBindTexture)
    ANGLE_FN(glBindVertexArray)
    ANGLE_FN(glBlendColor)
    ANGLE_FN(glBlendEquation)
    ANGLE_FN(glBlendEquationSeparate)
    ANGLE_FN(glBlendFunc)
    ANGLE_FN(glBlendFuncSeparate)
    ANGLE_FN(glBlitFramebuffer)
    ANGLE_FN(glBufferData)
    ANGLE_FN(glCheckFramebufferStatus)
    ANGLE_FN(glClear)
    ANGLE_FN(glClearColor)
    ANGLE_FN(glColorMask)
    ANGLE_FN(glCompileShader)
    ANGLE_FN(glCreateProgram)
    ANGLE_FN(glCreateShader)
    ANGLE_FN(glDeleteBuffers)
    ANGLE_FN(glDeleteFramebuffers)
    ANGLE_FN(glDeleteProgram)
    ANGLE_FN(glDeleteShader)
    ANGLE_FN(glDeleteTextures)
    ANGLE_FN(glDeleteVertexArrays)
    ANGLE_FN(glDisable)
    ANGLE_FN(glDrawArrays)
    ANGLE_FN(glEnable)
    ANGLE_FN(glEnableVertexAttribArray)
    ANGLE_FN(glFinish)
    ANGLE_FN(glFlush)
    ANGLE_FN(glFramebufferTexture2D)
    ANGLE_FN(glGenBuffers)
    ANGLE_FN(glGenFramebuffers)
    ANGLE_FN(glGenTextures)
    ANGLE_FN(glGenVertexArrays)
    ANGLE_FN(glGetError)
    ANGLE_FN(glGetIntegerv)
    ANGLE_FN(glGetProgramInfoLog)
    ANGLE_FN(glGetProgramiv)
    ANGLE_FN(glGetShaderInfoLog)
    ANGLE_FN(glGetShaderiv)
    ANGLE_FN(glGetString)
    ANGLE_FN(glGetUniformLocation)
    ANGLE_FN(glLinkProgram)
    ANGLE_FN(glPixelStorei)
    ANGLE_FN(glReadPixels)
    ANGLE_FN(glShaderSource)
    ANGLE_FN(glTexImage2D)
    ANGLE_FN(glTexParameteri)
    ANGLE_FN(glUniform1f)
    ANGLE_FN(glUniform1fv)
    ANGLE_FN(glUniform1i)
    ANGLE_FN(glUniform2f)
    ANGLE_FN(glUseProgram)
    ANGLE_FN(glVertexAttribPointer)
    ANGLE_FN(glViewport)
#undef ANGLE_FN
};

class AngleContext {
public:
    AngleContext() = default;
    ~AngleContext();
    static AngleContext *currentContext();
    // What is asked for in a format is had anyway: OpenGL ES 3.
    void setFormat(const QSurfaceFormat &) {}
    QSurfaceFormat format() const { return {}; }
    void setShareContext(AngleContext *context) { m_share = context; }
    AngleContext *shareContext() const { return m_share; }
    bool create();
    // The surface is not used: a context has a small one of its own, and
    // everything is drawn to framebuffers.
    bool makeCurrent(const void *surface);
    void doneCurrent();
    void moveToThread(QThread *) {} // a context belongs to no thread here
    bool isOpenGLES() const { return true; }
    bool hasExtension(const QByteArray &name) const;
    AngleFunctions *functions() { return &m_functions; }
    AngleFunctions *extraFunctions() { return &m_functions; }

private:
    Q_DISABLE_COPY(AngleContext)
    AngleContext *m_share = nullptr;
    void *m_context = nullptr, *m_surface = nullptr;
    AngleFunctions m_functions;
};

class AngleFramebuffer {
public:
    enum Attachment { NoAttachment };
    explicit AngleFramebuffer(const QSize &size, Attachment = NoAttachment);
    AngleFramebuffer(int width, int height) : AngleFramebuffer(QSize(width, height)) {}
    ~AngleFramebuffer();
    unsigned handle() const { return m_framebuffer; }
    unsigned texture() const { return m_texture; }
    QSize size() const { return m_size; }
    QImage toImage() const;

private:
    Q_DISABLE_COPY(AngleFramebuffer)
    QSize m_size;
    unsigned m_texture = 0, m_framebuffer = 0;
};

// Both are in the one file every other includes, as the engine's headers name
// a class ahead of including the header it is in.
#define QOpenGLFunctions AngleFunctions
#define QOpenGLExtraFunctions AngleFunctions
#define QOpenGLContext AngleContext
#define QOpenGLFramebufferObject AngleFramebuffer

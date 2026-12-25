#pragma once
// The part of OpenGL the engine draws with, done by Metal, behind the names
// of Qt's own classes for OpenGL. The files beside this one that are named as
// Qt's headers are found before them, so the engine and what hosts it are the
// same source as on Linux and Windows, where these are Qt's. They have what
// Trance uses of each class, and no more: a function the engine takes up
// later doesn't compile until it is here.
//
// This is not OpenGL in general. It knows how the engine draws: triangles
// only, one picture drawn to at a time, no depth, and textures without
// smaller copies of themselves. metalgl.mm says what it relies on.
#include <QtGui/qopengl.h>
#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QSurfaceFormat>
#include <memory>

class QThread;
struct Drawing; // metalgl.mm's

// Each does what OpenGL's function of the name does, in the context current
// on this thread.
class MetalFunctions {
public:
    void initializeOpenGLFunctions() {}
    // Shaders and programs. These, and no others, may be called on another
    // thread, in a context that shares with the one drawing.
    static GLuint glCreateShader(GLenum type);
    static void glShaderSource(GLuint shader, GLsizei count, const char *const *text, const GLint *lengths);
    static void glCompileShader(GLuint shader);
    static void glGetShaderiv(GLuint shader, GLenum what, GLint *value);
    static void glGetShaderInfoLog(GLuint shader, GLsizei room, GLsizei *length, char *log);
    static void glDeleteShader(GLuint shader);
    static GLuint glCreateProgram();
    static void glAttachShader(GLuint program, GLuint shader);
    static void glLinkProgram(GLuint program);
    static void glGetProgramiv(GLuint program, GLenum what, GLint *value);
    static void glGetProgramInfoLog(GLuint program, GLsizei room, GLsizei *length, char *log);
    static void glDeleteProgram(GLuint program);

    static void glUseProgram(GLuint program);
    static GLint glGetUniformLocation(GLuint program, const char *name);
    static void glUniform1i(GLint at, GLint x);
    static void glUniform1f(GLint at, GLfloat x);
    static void glUniform2f(GLint at, GLfloat x, GLfloat y);
    static void glUniform1fv(GLint at, GLsizei count, const GLfloat *values);

    static void glGenTextures(GLsizei count, GLuint *names);
    static void glDeleteTextures(GLsizei count, const GLuint *names);
    static void glActiveTexture(GLenum unit);
    static void glBindTexture(GLenum target, GLuint name);
    static void glTexParameteri(GLenum target, GLenum what, GLint value);
    static void glPixelStorei(GLenum what, GLint value);
    static void glTexImage2D(GLenum target, GLint level, GLint kept, GLsizei width, GLsizei height, GLint border,
                             GLenum format, GLenum type, const void *pixels);

    static void glGenFramebuffers(GLsizei count, GLuint *names);
    static void glDeleteFramebuffers(GLsizei count, const GLuint *names);
    static void glBindFramebuffer(GLenum target, GLuint name);
    static void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum kind, GLuint texture, GLint level);
    static GLenum glCheckFramebufferStatus(GLenum target);
    static void glBlitFramebuffer(GLint fromLeft, GLint fromBottom, GLint fromRight, GLint fromTop, GLint left,
                                  GLint bottom, GLint right, GLint top, GLbitfield what, GLenum filter);
    static void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type,
                             void *pixels);

    static void glGenBuffers(GLsizei count, GLuint *names);
    static void glDeleteBuffers(GLsizei count, const GLuint *names);
    static void glBindBuffer(GLenum target, GLuint name);
    static void glBufferData(GLenum target, GLsizeiptr bytes, const void *data, GLenum usage);
    static void glGenVertexArrays(GLsizei count, GLuint *names);
    static void glDeleteVertexArrays(GLsizei count, const GLuint *names);
    static void glBindVertexArray(GLuint name);
    static void glEnableVertexAttribArray(GLuint index);
    static void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,
                                      const void *offset);

    static void glEnable(GLenum what);
    static void glDisable(GLenum what);
    static void glColorMask(GLboolean, GLboolean, GLboolean, GLboolean) {} // always all four
    static void glBlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
    static void glBlendEquation(GLenum mode) { glBlendEquationSeparate(mode, mode); }
    static void glBlendEquationSeparate(GLenum color, GLenum alpha);
    static void glBlendFunc(GLenum from, GLenum to) { glBlendFuncSeparate(from, to, from, to); }
    static void glBlendFuncSeparate(GLenum from, GLenum to, GLenum fromAlpha, GLenum toAlpha);
    static void glViewport(GLint x, GLint y, GLsizei width, GLsizei height);
    static void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
    static void glClear(GLbitfield what);
    static void glDrawArrays(GLenum mode, GLint first, GLsizei count);

    // Hands the graphics card what has been drawn so far. Whoever shows the
    // picture calls it before handing over what reads it.
    static void glFlush();
    static void glFinish();
    static GLenum glGetError();
    static const GLubyte *glGetString(GLenum what);
    static void glGetIntegerv(GLenum what, GLint *value);
};

class MetalContext {
public:
    MetalContext();
    ~MetalContext();
    static MetalContext *currentContext();
    void setFormat(const QSurfaceFormat &format) { m_format = format; }
    QSurfaceFormat format() const { return m_format; }
    void setShareContext(MetalContext *context) { m_share = context; }
    MetalContext *shareContext() const { return m_share; }
    bool create();
    // The same on Metal's device and queue that are already had
    // (id<MTLDevice>, id<MTLCommandQueue>): what is drawn on one queue is
    // drawn in the order it was handed over.
    bool create(void *device, void *queue);
    // Everything is drawn to framebuffers, so the surface is not used.
    bool makeCurrent(const void *surface);
    void doneCurrent();
    void moveToThread(QThread *) {} // a context belongs to no thread here
    bool isOpenGLES() const { return false; }
    bool hasExtension(const QByteArray &) const { return false; }
    MetalFunctions *functions() { return &m_functions; }
    MetalFunctions *extraFunctions() { return &m_functions; }

    // The id<MTLTexture> a texture is.
    void *texture(unsigned name) const;
    // What has been asked of the card since the context was made.
    struct Work {
        int passes = 0, draws = 0, pipelines = 0;
        double cardMs = 0; // of the frames it has finished
    };
    Work work() const;

private:
    Q_DISABLE_COPY(MetalContext)
    friend Drawing;
    MetalContext *m_share = nullptr;
    QSurfaceFormat m_format;
    std::unique_ptr<Drawing> m_drawing;
    MetalFunctions m_functions;
};

class MetalFramebuffer {
public:
    enum Attachment { NoAttachment };
    explicit MetalFramebuffer(const QSize &size, Attachment = NoAttachment);
    MetalFramebuffer(int width, int height) : MetalFramebuffer(QSize(width, height)) {}
    ~MetalFramebuffer();
    unsigned handle() const { return m_framebuffer; }
    unsigned texture() const { return m_texture; }
    QSize size() const { return m_size; }
    QImage toImage() const;

private:
    Q_DISABLE_COPY(MetalFramebuffer)
    QSize m_size;
    unsigned m_texture = 0, m_framebuffer = 0;
};

// All in the one file every other includes, as the engine's headers name a
// class ahead of including the header it is in.
#define QOpenGLFunctions MetalFunctions
#define QOpenGLExtraFunctions MetalFunctions
#define QOpenGLContext MetalContext
#define QOpenGLFramebufferObject MetalFramebuffer

#pragma once
// OpenGL that does nothing and says all is well: with it, what is left of a
// frame is the engine's own work, which no way of drawing can take away.
#include <QtGui/qopengl.h>
#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QSurfaceFormat>

class NoFunctions {
public:
    void initializeOpenGLFunctions() {}
#define NOTHING(name) template <class... A> static void name(A...) {}
#define NAMES(name) template <class C> static void name(C count, GLuint *names) { for (C i = 0; i < count; ++i) names[i] = 1; }
#define ONE(name) template <class... A> static int name(A...) { return 1; }
#define YES(name) template <class T> static void name(GLuint, GLenum, T *value) { *value = 1; }
    NOTHING(glActiveTexture) NOTHING(glAttachShader) NOTHING(glBindBuffer) NOTHING(glBindFramebuffer)
    NOTHING(glBindTexture) NOTHING(glBindVertexArray) NOTHING(glBlendColor) NOTHING(glBlendEquation)
    NOTHING(glBlendEquationSeparate) NOTHING(glBlendFunc) NOTHING(glBlendFuncSeparate) NOTHING(glBlitFramebuffer)
    NOTHING(glBufferData) NOTHING(glClear) NOTHING(glClearColor) NOTHING(glColorMask) NOTHING(glCompileShader)
    NOTHING(glDeleteBuffers) NOTHING(glDeleteFramebuffers) NOTHING(glDeleteProgram) NOTHING(glDeleteShader)
    NOTHING(glDeleteTextures) NOTHING(glDeleteVertexArrays) NOTHING(glDisable) NOTHING(glDrawArrays) NOTHING(glEnable)
    NOTHING(glEnableVertexAttribArray) NOTHING(glFinish) NOTHING(glFlush) NOTHING(glFramebufferTexture2D)
    NOTHING(glGetProgramInfoLog) NOTHING(glGetShaderInfoLog) NOTHING(glLinkProgram) NOTHING(glPixelStorei)
    NOTHING(glReadPixels) NOTHING(glShaderSource) NOTHING(glTexImage2D) NOTHING(glTexParameteri) NOTHING(glUniform1f)
    NOTHING(glUniform1fv) NOTHING(glUniform1i) NOTHING(glUniform2f) NOTHING(glUseProgram)
    NOTHING(glVertexAttribPointer) NOTHING(glViewport)
    NAMES(glGenBuffers) NAMES(glGenFramebuffers) NAMES(glGenTextures) NAMES(glGenVertexArrays)
    ONE(glCreateProgram) ONE(glCreateShader) ONE(glGetUniformLocation)
    YES(glGetProgramiv) YES(glGetShaderiv)
    static GLenum glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
    static GLenum glGetError() { return GL_NO_ERROR; }
    static const char *glGetString(GLenum) { return "nothing"; }
    static void glGetIntegerv(GLenum, GLint *value) { *value = 16384; }
#undef NOTHING
#undef NAMES
#undef ONE
#undef YES
};

class NoContext {
public:
    static NoContext *currentContext() { static NoContext one; return &one; }
    void setFormat(const QSurfaceFormat &) {}
    bool create() { return true; }
    bool makeCurrent(const void *) { return true; }
    bool isOpenGLES() const { return false; }
    bool hasExtension(const QByteArray &) const { return false; }
    NoFunctions *functions() { static NoFunctions all; return &all; }
};

class NoFramebuffer {
public:
    NoFramebuffer(int width, int height) : m_size(width, height) {}
    unsigned handle() const { return 1; }
    QImage toImage() const { return QImage(m_size, QImage::Format_RGB32); }

private:
    QSize m_size;
};

#define QOpenGLFunctions NoFunctions
#define QOpenGLExtraFunctions NoFunctions
#define QOpenGLContext NoContext
#define QOpenGLFramebufferObject NoFramebuffer

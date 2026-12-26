// 4D CASE CFD - minimal OpenGL 3.3 core loader (only what the renderer uses)
#pragma once
#include <windows.h>
#include <GL/gl.h>
#include <cstddef>

typedef char GLchar;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_TEXTURE0 0x84C0
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_RGBA8 0x8058
#define GL_MULTISAMPLE 0x809D
#define GL_TEXTURE_2D_MULTISAMPLE 0x9100
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_MAX_SAMPLES 0x8D57
#define GL_FUNC_ADD 0x8006
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_UNSIGNED_INT 0x1405

#define GLFUNCS(X) \
    X(void, glGenBuffers, GLsizei, GLuint*) \
    X(void, glDeleteBuffers, GLsizei, const GLuint*) \
    X(void, glBindBuffer, GLenum, GLuint) \
    X(void, glBufferData, GLenum, GLsizeiptr, const void*, GLenum) \
    X(void, glBufferSubData, GLenum, GLintptr, GLsizeiptr, const void*) \
    X(void, glGenVertexArrays, GLsizei, GLuint*) \
    X(void, glDeleteVertexArrays, GLsizei, const GLuint*) \
    X(void, glBindVertexArray, GLuint) \
    X(void, glEnableVertexAttribArray, GLuint) \
    X(void, glDisableVertexAttribArray, GLuint) \
    X(void, glVertexAttribPointer, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) \
    X(void, glVertexAttrib1f, GLuint, GLfloat) \
    X(void, glVertexAttrib3f, GLuint, GLfloat, GLfloat, GLfloat) \
    X(GLuint, glCreateShader, GLenum) \
    X(void, glShaderSource, GLuint, GLsizei, const GLchar* const*, const GLint*) \
    X(void, glCompileShader, GLuint) \
    X(void, glGetShaderiv, GLuint, GLenum, GLint*) \
    X(void, glGetShaderInfoLog, GLuint, GLsizei, GLsizei*, GLchar*) \
    X(void, glDeleteShader, GLuint) \
    X(GLuint, glCreateProgram, void) \
    X(void, glAttachShader, GLuint, GLuint) \
    X(void, glBindAttribLocation, GLuint, GLuint, const GLchar*) \
    X(void, glLinkProgram, GLuint) \
    X(void, glGetProgramiv, GLuint, GLenum, GLint*) \
    X(void, glGetProgramInfoLog, GLuint, GLsizei, GLsizei*, GLchar*) \
    X(void, glUseProgram, GLuint) \
    X(void, glDeleteProgram, GLuint) \
    X(GLint, glGetUniformLocation, GLuint, const GLchar*) \
    X(void, glUniform1i, GLint, GLint) \
    X(void, glUniform1f, GLint, GLfloat) \
    X(void, glUniform2f, GLint, GLfloat, GLfloat) \
    X(void, glUniform3f, GLint, GLfloat, GLfloat, GLfloat) \
    X(void, glUniform4f, GLint, GLfloat, GLfloat, GLfloat, GLfloat) \
    X(void, glUniformMatrix4fv, GLint, GLsizei, GLboolean, const GLfloat*) \
    X(void, glGenFramebuffers, GLsizei, GLuint*) \
    X(void, glDeleteFramebuffers, GLsizei, const GLuint*) \
    X(void, glBindFramebuffer, GLenum, GLuint) \
    X(void, glFramebufferTexture2D, GLenum, GLenum, GLenum, GLuint, GLint) \
    X(void, glFramebufferRenderbuffer, GLenum, GLenum, GLenum, GLuint) \
    X(GLenum, glCheckFramebufferStatus, GLenum) \
    X(void, glGenRenderbuffers, GLsizei, GLuint*) \
    X(void, glDeleteRenderbuffers, GLsizei, const GLuint*) \
    X(void, glBindRenderbuffer, GLenum, GLuint) \
    X(void, glRenderbufferStorage, GLenum, GLenum, GLsizei, GLsizei) \
    X(void, glRenderbufferStorageMultisample, GLenum, GLsizei, GLenum, GLsizei, GLsizei) \
    X(void, glBlitFramebuffer, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) \
    X(void, glActiveTexture, GLenum) \
    X(void, glGenerateMipmap, GLenum)

#define GL_DECL(ret, name, ...) typedef ret(APIENTRY* PFN_##name)(__VA_ARGS__); extern PFN_##name name;
GLFUNCS(GL_DECL)
#undef GL_DECL

bool loadGL();  // call with a current context; false if a function is missing

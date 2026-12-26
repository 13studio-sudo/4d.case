#pragma once
#include <GL/glew.h>
#include <string>

namespace cr {
std::string readTextFile(const std::string& path);
GLuint compileCompute(const std::string& path, std::string& err);
GLuint makeTex2D(GLenum fmt, int w, int h, GLenum filter = GL_LINEAR);
void setUniform(GLuint prog, const char* name, int v);
void setUniform(GLuint prog, const char* name, float v);
void setUniform(GLuint prog, const char* name, float x, float y, float z);
}

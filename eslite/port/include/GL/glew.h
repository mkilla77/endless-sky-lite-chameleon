// ES-lite port: the OpenGL calls Endless Sky makes, as do-nothing functions
// that keep counts. The CPU still builds every draw call (positions, uniforms,
// vertex data); only the GPU work is skipped. On the core, the same call sites
// write blitter command lists. Constant values are the real GL ones.
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef void GLvoid;
typedef signed char GLbyte;
typedef unsigned char GLubyte;
typedef short GLshort;
typedef unsigned short GLushort;
typedef int GLint;
typedef unsigned int GLuint;
typedef int GLsizei;
typedef float GLfloat;
typedef float GLclampf;
typedef double GLdouble;
typedef char GLchar;
typedef ptrdiff_t GLintptr;
typedef ptrdiff_t GLsizeiptr;

#define GL_FALSE 0
#define GL_TRUE 1
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_ONE 1
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DEPTH_TEST 0x0B71
#define GL_VIEWPORT 0x0BA2
#define GL_BLEND 0x0BE2
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_WIDTH 0x1000
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_COLOR 0x1800
#define GL_RED 0x1903
#define GL_RGBA 0x1908
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_RGBA8 0x8058
#define GL_TEXTURE_3D 0x806F
#define GL_PROXY_TEXTURE_3D 0x8070
#define GL_TEXTURE_WRAP_R 0x8072
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_R8 0x8229
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_ARRAY_BUFFER 0x8892
#define GL_STREAM_DRAW 0x88E0
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_SHADING_LANGUAGE_VERSION 0x8B8C
#define GL_TEXTURE_2D_ARRAY 0x8C1A
#define GL_PROXY_TEXTURE_2D_ARRAY 0x8C1B
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER 0x8D40
#define GL_FRAMEBUFFER_EXT GL_FRAMEBUFFER
#define GL_FRAMEBUFFER_COMPLETE_EXT GL_FRAMEBUFFER_COMPLETE
#define GL_COLOR_ATTACHMENT0_EXT GL_COLOR_ATTACHMENT0

#define GLEW_OK 0
#define GLEW_ERROR_NO_GLX_DISPLAY 4

// What the game asked the GPU to do, for the benchmark report.
struct PortGLStats {
	unsigned long drawCalls = 0;
	unsigned long vertices = 0;
	unsigned long uniformCalls = 0;
	unsigned long textureBinds = 0;
	unsigned long programBinds = 0;
	unsigned long bufferUploads = 0;
	unsigned long bufferBytes = 0;
	unsigned long textureUploads = 0;
};
inline PortGLStats portGLStats;
inline GLuint portGLNextName = 1;
inline GLboolean glewExperimental = GL_FALSE;

static inline GLenum glewInit(void) { return GLEW_OK; }
// ES passes names as unsigned int* and as uint32_t* (unsigned long on newlib rv32), so these take either.
template<class T>
static inline void portGLGen(GLsizei n, T *names) { for(GLsizei i = 0; i < n; ++i) names[i] = portGLNextName++; }

static inline void glActiveTexture(GLenum) {}
static inline void glAttachShader(GLuint, GLuint) {}
static inline void glBindBuffer(GLenum, GLuint) {}
static inline void glBindFramebuffer(GLenum, GLuint) {}
static inline void glBindFramebufferEXT(GLenum, GLuint) {}
static inline void glBindTexture(GLenum, GLuint) { ++portGLStats.textureBinds; }
static inline void glBindVertexArray(GLuint) {}
static inline void glBlendFunc(GLenum, GLenum) {}
static inline void glBufferData(GLenum, GLsizeiptr size, const void *, GLenum)
{
	++portGLStats.bufferUploads;
	portGLStats.bufferBytes += static_cast<unsigned long>(size);
}
static inline GLenum glCheckFramebufferStatus(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
static inline GLenum glCheckFramebufferStatusEXT(GLenum) { return GL_FRAMEBUFFER_COMPLETE; }
namespace PortRender { void Clear(); }
static inline void glClear(GLbitfield) { PortRender::Clear(); }
static inline void glClearBufferfv(GLenum, GLint, const GLfloat *) {}
static inline void glClearColor(GLfloat, GLfloat, GLfloat, GLfloat) {}
static inline void glCompileShader(GLuint) {}
static inline GLuint glCreateProgram(void) { return portGLNextName++; }
static inline GLuint glCreateShader(GLenum) { return portGLNextName++; }
template<class T>
static inline void glDeleteFramebuffers(GLsizei, const T *) {}
template<class T>
static inline void glDeleteFramebuffersEXT(GLsizei, const T *) {}
template<class T>
static inline void glDeleteTextures(GLsizei, const T *) {}
template<class T>
static inline void glDeleteBuffers(GLsizei, const T *) {}
template<class T>
static inline void glDeleteVertexArrays(GLsizei, const T *) {}
static inline void glDeleteProgram(GLuint) {}
static inline void glDeleteShader(GLuint) {}
static inline void glDetachShader(GLuint, GLuint) {}
static inline void glDisable(GLenum) {}
static inline void glDisableVertexAttribArray(GLuint) {}
static inline void glDrawArrays(GLenum, GLint, GLsizei count)
{
	++portGLStats.drawCalls;
	portGLStats.vertices += static_cast<unsigned long>(count);
}
static inline void glDrawBuffers(GLsizei, const GLenum *) {}
static inline void glEnable(GLenum) {}
static inline void glEnableVertexAttribArray(GLuint) {}
static inline void glFramebufferTexture2D(GLenum, GLenum, GLenum, GLuint, GLint) {}
static inline void glFramebufferTexture2DEXT(GLenum, GLenum, GLenum, GLuint, GLint) {}
template<class T>
static inline void glGenBuffers(GLsizei n, T *names) { portGLGen(n, names); }
template<class T>
static inline void glGenFramebuffers(GLsizei n, T *names) { portGLGen(n, names); }
template<class T>
static inline void glGenFramebuffersEXT(GLsizei n, T *names) { portGLGen(n, names); }
template<class T>
static inline void glGenTextures(GLsizei n, T *names) { portGLGen(n, names); }
template<class T>
static inline void glGenVertexArrays(GLsizei n, T *names) { portGLGen(n, names); }
static inline GLint glGetAttribLocation(GLuint, const GLchar *) { return 0; }
static inline GLint glGetUniformLocation(GLuint, const GLchar *) { return 0; }
static inline void glGetIntegerv(GLenum pname, GLint *data)
{
	if(pname == GL_VIEWPORT)
	{
		data[0] = 0;
		data[1] = 0;
		data[2] = 1024;
		data[3] = 768;
	}
	else
		data[0] = 0;
}
static inline void glGetProgramiv(GLuint, GLenum pname, GLint *value) { *value = pname == GL_LINK_STATUS; }
static inline void glGetShaderiv(GLuint, GLenum pname, GLint *value) { *value = pname == GL_COMPILE_STATUS; }
static inline void glGetProgramInfoLog(GLuint, GLsizei, GLsizei *length, GLchar *log)
{
	if(length)
		*length = 0;
	if(log)
		log[0] = 0;
}
static inline void glGetShaderInfoLog(GLuint, GLsizei, GLsizei *length, GLchar *log)
{
	if(length)
		*length = 0;
	if(log)
		log[0] = 0;
}
static inline const GLubyte *glGetString(GLenum name)
{
	if(name == GL_VERSION)
		return reinterpret_cast<const GLubyte *>("3.3 (ES-lite stub)");
	if(name == GL_SHADING_LANGUAGE_VERSION)
		return reinterpret_cast<const GLubyte *>("3.30");
	return reinterpret_cast<const GLubyte *>("");
}
static inline void glGetTexLevelParameteriv(GLenum, GLint, GLenum, GLint *value) { *value = 1; }
static inline void glLinkProgram(GLuint) {}
static inline void glShaderSource(GLuint, GLsizei, const GLchar *const *, const GLint *) {}
static inline void glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)
{
	++portGLStats.textureUploads;
}
static inline void glTexImage3D(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum,
	const void *)
{
	++portGLStats.textureUploads;
}
static inline void glTexSubImage2D(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *) {}
static inline void glTexSubImage3D(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum,
	const void *) {}
static inline void glTexParameteri(GLenum, GLenum, GLint) {}
static inline void glUniform1f(GLint, GLfloat) { ++portGLStats.uniformCalls; }
static inline void glUniform1i(GLint, GLint) { ++portGLStats.uniformCalls; }
static inline void glUniform2f(GLint, GLfloat, GLfloat) { ++portGLStats.uniformCalls; }
static inline void glUniform2fv(GLint, GLsizei, const GLfloat *) { ++portGLStats.uniformCalls; }
static inline void glUniform4f(GLint, GLfloat, GLfloat, GLfloat, GLfloat) { ++portGLStats.uniformCalls; }
static inline void glUniform4fv(GLint, GLsizei, const GLfloat *) { ++portGLStats.uniformCalls; }
static inline void glUniformMatrix2fv(GLint, GLsizei, GLboolean, const GLfloat *) { ++portGLStats.uniformCalls; }
static inline void glUniformMatrix4fv(GLint, GLsizei, GLboolean, const GLfloat *) { ++portGLStats.uniformCalls; }
static inline void glUseProgram(GLuint) { ++portGLStats.programBinds; }
static inline void glVertexAttribPointer(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *) {}
static inline void glViewport(GLint, GLint, GLsizei, GLsizei) {}

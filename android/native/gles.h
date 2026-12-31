// Only the desktop GL calls used by wiikit's renderer. The Android build
// links against libGLESv3 directly, including the ES 3.2 entry points.
#pragma once
#include <GLES3/gl32.h>
#include <cstdint>
#include "draw_stats.h"

#define WIIKIT_GL_FUNCS(X)

// The ES shader emits a single colour. Its replacement alpha also drives
// the blend factors when GX requests destination alpha.
#define GL_SRC1_COLOR GL_SRC_COLOR
#define GL_SRC1_ALPHA GL_SRC_ALPHA
#define GL_ONE_MINUS_SRC1_COLOR GL_ONE_MINUS_SRC_COLOR
#define GL_ONE_MINUS_SRC1_ALPHA GL_ONE_MINUS_SRC_ALPHA

// The vertex shader converts clip-space Z to [-w,w] on ES.
constexpr GLenum GL_LOWER_LEFT = 0x8CA1, GL_ZERO_TO_ONE = 0x935F;
inline void glClipControl(GLenum, GLenum) {}
inline void glClearDepth(double z) { glClearDepthf(static_cast<float>(z)); }
void glViewportIndexedf(GLuint, GLfloat x, GLfloat y, GLfloat width, GLfloat height);
// Counts cover only multi-piece GX submissions on the calling render thread.
// Each call into the driver counts once, including an EXT multi-draw call.
TlsDrawStats tls_gles_draw_stats();
void tls_gles_batch(bool enabled);
void tls_gles_restart(bool enabled);
// Renderer thread only. The supplied VAO and its quad EBO stay owned by WiiKit.
bool tls_gles_restart_start(GLuint vao, GLuint restore_ibo);
void tls_gles_restart_stop();
void glMultiDrawArrays(GLenum mode, const GLint* first, const GLsizei* count, GLsizei n);
// video.cpp uses this adapter exclusively with the built-in quad index table.
void glMultiDrawElementsBaseVertex(GLenum mode, const GLsizei* count, GLenum type,
                                   const void* const* offsets, GLsizei n, const GLint* bases);

// Names generated here are first bound by the corresponding storage or
// setup functions. All texture objects in video.cpp are GL_TEXTURE_2D.
inline void glCreateVertexArrays(GLsizei n, GLuint* ids) { glGenVertexArrays(n, ids); }
inline void glCreateBuffers(GLsizei n, GLuint* ids) { glGenBuffers(n, ids); }
inline void glCreateFramebuffers(GLsizei n, GLuint* ids) { glGenFramebuffers(n, ids); }
inline void glCreateSamplers(GLsizei n, GLuint* ids) { glGenSamplers(n, ids); }
inline void glCreateTextures(GLenum, GLsizei n, GLuint* ids) { glGenTextures(n, ids); }

void glVertexArrayVertexBuffer(GLuint vao, GLuint index, GLuint buffer, GLintptr offset, GLsizei stride);
void glVertexArrayElementBuffer(GLuint vao, GLuint buffer);
void glEnableVertexArrayAttrib(GLuint vao, GLuint index);
void glVertexArrayAttribFormat(GLuint vao, GLuint index, GLint n, GLenum type, GLboolean norm, GLuint offset);
void glVertexArrayAttribIFormat(GLuint vao, GLuint index, GLint n, GLenum type, GLuint offset);
void glVertexArrayAttribBinding(GLuint vao, GLuint index, GLuint binding);

void glBindTextureUnit(GLuint unit, GLuint texture);
void glTextureStorage2D(GLuint texture, GLsizei levels, GLenum format, GLsizei w, GLsizei h);
void glTextureSubImage2D(GLuint texture, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                         GLenum format, GLenum type, const void* pixels);
void glCompressedTextureSubImage2D(GLuint texture, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                                   GLenum format, GLsizei size, const void* data);
void glTextureParameteri(GLuint texture, GLenum name, GLint value);
void glGenerateTextureMipmap(GLuint texture);
void glGetTextureImage(GLuint texture, GLint level, GLenum format, GLenum type, GLsizei size, void* pixels);

void glNamedFramebufferTexture(GLuint fbo, GLenum attachment, GLuint texture, GLint level);
GLenum glCheckNamedFramebufferStatus(GLuint fbo, GLenum target);
void glBlitNamedFramebuffer(GLuint src, GLuint dst, GLint sx0, GLint sy0, GLint sx1, GLint sy1,
                            GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter);

// Only rings with coherent persistent writes are eligible for native storage.
// Call once before renderer startup. A compatible driver is checked afterwards.
void tls_gles_stream(bool enable);
#ifdef TLS_PORTABLE
// Render thread only, with the renderer's EGL context current.
bool tls_gles_unpack_start();
void tls_gles_unpack_stop();
#endif
constexpr GLbitfield GL_MAP_PERSISTENT_BIT = 0x40, GL_MAP_COHERENT_BIT = 0x80, GL_CLIENT_STORAGE_BIT = 0x200;
void glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void* data, GLbitfield flags);
void* glMapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr size, GLbitfield flags);
GLboolean glUnmapNamedBuffer(GLuint buffer);
void glGetNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, void* data);
// Call after writing a range of a vertex, index or uniform ring
// and before the first GL command that consumes its contents.
void tls_gles_upload(GLuint buffer, GLintptr offset, GLsizeiptr size);

// Only for ranges with exclusive CPU ownership until the next draw. The
// vertex and uniform rings enforce this using fences before quarter reuse.
void tls_gles_upload_fenced(GLuint buffer, GLintptr offset, GLsizeiptr size);
void tls_gles_bind_uniform(GLuint binding, GLuint buffer, GLintptr offset, GLsizeiptr size);
struct TlsStreamStats {
    uint64_t direct = 0, mapped = 0, staged = 0, bytes = 0, binds = 0;
    uint64_t upload_ns = 0, bind_ns = 0;
    uint64_t unpack_bytes = 0, unpack_calls = 0, unpack_busy = 0;
};
TlsStreamStats tls_gles_take_stream_stats();

// ES 3.2 does not guarantee glReadPixels(GL_DEPTH_COMPONENT, GL_FLOAT).
bool tls_gles_read_depth(GLuint depth, GLsizei width, GLsizei height, float* pixels);

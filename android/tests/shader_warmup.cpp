// Run via bash android/tests/shader_warmup.sh.
#include "gles.h"
#include "shader_warmup.h"
#include "shaders.h"
#include <EGL/egl.h>
#include <cassert>
#include <cstdio>

void gx_shader_gen(const uint32_t*, const uint32_t*, uint8_t, std::string&, std::string&);
void gx_uber_gen(std::string&, std::string&);

static GLuint link_pair(const std::string& vs, const std::string& fs) {
    auto attach = [](GLuint p, GLenum stage, const std::string& desktop) {
        const auto es = tls_gles_shader(desktop);
        const char* s = es.c_str();
        const auto sh = glCreateShader(stage);
        glShaderSource(sh, 1, &s, nullptr);
        glCompileShader(sh);
        GLint ok = 0;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        assert(ok);
        glAttachShader(p, sh);
        glDeleteShader(sh);
    };
    GLuint p = glCreateProgram();
    attach(p, GL_VERTEX_SHADER, vs);
    attach(p, GL_FRAGMENT_SHADER, fs);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    assert(ok);
    return p;
}

static auto state() {
    std::vector<GLint64> s;
    GLint n;
    for (auto key : {GL_DRAW_FRAMEBUFFER_BINDING, GL_READ_FRAMEBUFFER_BINDING, GL_RENDERBUFFER_BINDING,
                     GL_CURRENT_PROGRAM, GL_VERTEX_ARRAY_BINDING, GL_ARRAY_BUFFER_BINDING,
                     GL_UNIFORM_BUFFER_BINDING, GL_ACTIVE_TEXTURE}) {
        glGetIntegerv(key, &n);
        s.push_back(n);
    }
    const auto active = n;
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    for (GLint v : viewport) s.push_back(v);
    for (GLuint i = 0; i < 8; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &n);
        s.push_back(n);
        glGetIntegerv(GL_SAMPLER_BINDING, &n);
        s.push_back(n);
    }
    glActiveTexture(active);
    for (GLuint i = 0; i < 4; ++i) {
        glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, i, &n);
        s.push_back(n);
        for (auto q : {GL_UNIFORM_BUFFER_START, GL_UNIFORM_BUFFER_SIZE}) {
            GLint64 x;
            glGetInteger64i_v(q, i, &x);
            s.push_back(x);
        }
    }
    assert(glGetError() == GL_NO_ERROR);
    return s;
}

int main() {
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(d, nullptr, nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint count = 0;
    assert(eglChooseConfig(d, attrs, &cfg, 1, &count) && count);
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    const EGLint size[] = {EGL_WIDTH, 4, EGL_HEIGHT, 4, EGL_NONE};
    auto surf = eglCreatePbufferSurface(d, cfg, size);
    auto ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, version);
    assert(eglMakeCurrent(d, surf, surf, ctx));

    std::string v, f;
    gx_uber_gen(v, f);
    auto uber = link_pair(v, f);
    uint32_t bp[256]{}, xf[0x1058]{};
    bp[0xf3] = 0x3f0000;
    gx_shader_gen(bp, xf, 0, v, f);
    auto a = link_pair(v, f);
    xf[0x103f] = 1;
    bp[0] = 1;
    bp[0x28] = 0x40;
    bp[0xc0] = 0xfff8;
    gx_shader_gen(bp, xf, 0, v, f);
    auto b = link_pair(v, f);
    auto unlinked = glCreateProgram();

    const auto before = state();
    assert(tls_warm_shaders(0, {}) == 0);
    assert(tls_warm_shaders(uber, {}) == 1);
    assert(state() == before);

    GLuint fb[2], rb, tex[8], sam[8], vao, buffers[4];
    glGenFramebuffers(2, fb);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb[1]);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glGenTextures(8, tex);
    glGenSamplers(8, sam);
    for (GLuint i = 0; i < 8; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glBindSampler(i, sam[i]);
    }
    glActiveTexture(GL_TEXTURE3);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(4, buffers);
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    GLint align = 0;
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &align);
    glBindBuffer(GL_UNIFORM_BUFFER, buffers[1]);
    glBufferData(GL_UNIFORM_BUFFER, align + 4096, nullptr, GL_STATIC_DRAW);
    glBindBufferRange(GL_UNIFORM_BUFFER, 1, buffers[1], align, 2048);
    glBindBuffer(GL_UNIFORM_BUFFER, buffers[2]);
    glBufferData(GL_UNIFORM_BUFFER, 4096, nullptr, GL_STATIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, buffers[2]);
    glBindBuffer(GL_UNIFORM_BUFFER, buffers[3]);
    glViewport(6, 7, 8, 9);
    glUseProgram(b);
    const auto custom = state();
    assert(tls_warm_shaders(uber, {{"a", a}, {"b", b}, {"miss", 0}, {"invalid", unlinked}, {"same", uber}}) == 3);
    assert(state() == custom);
    assert(tls_warm_shaders(0, {{"a", a}}) == 1);
    assert(state() == custom);
    glFinish();
    assert(glGetError() == GL_NO_ERROR);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, ctx);
    eglDestroySurface(d, surf);
    eglTerminate(d);
    std::puts("PASS   GLES startup warm-up, GX, textured GX, stand-in, empty and invalid entries, binding restoration");
}

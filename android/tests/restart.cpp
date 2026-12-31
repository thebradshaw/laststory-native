// Draw synthetic multi-piece runs in a real GLES 3.2 context. Suppress the
// desktop driver's EXT path and count submissions independently of telemetry.
#include "gles.h"
#include <EGL/egl.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static uint64_t arrays, indexed, indices;
static unsigned polls;
static GLenum forced;
extern "C" {
decltype(glGetStringi) __real_glGetStringi;
decltype(glDrawArrays) __real_glDrawArrays;
decltype(glDrawElementsBaseVertex) __real_glDrawElementsBaseVertex;
decltype(glClientWaitSync) __real_glClientWaitSync;
GLenum __wrap_glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) {
    assert(flags == 0 && timeout == 0);
    ++polls;
    return forced ? forced : __real_glClientWaitSync(sync, flags, timeout);
}
const GLubyte* __wrap_glGetStringi(GLenum name, GLuint index) {
    const auto* s = __real_glGetStringi(name, index);
    if (s && !std::strcmp(reinterpret_cast<const char*>(s), "GL_EXT_multi_draw_arrays"))
        return reinterpret_cast<const GLubyte*>("GL_TEST_absent");
    return s;
}
void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    ++arrays;
    __real_glDrawArrays(mode, first, count);
}
void __wrap_glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type, const void* offset, GLint base) {
    ++indexed;
    indices += count;
    __real_glDrawElementsBaseVertex(mode, count, type, offset, base);
}
}

namespace {
constexpr int side = 512, batches = 32, pieces = 32;
GLuint vao, buffers[3], program;
GLint shade;
bool prior_restart;
struct Position { float x, y; };

void verify_state() {
    auto check = [](GLenum name, GLuint expected) {
        GLint got = 0;
        glGetIntegerv(name, &got);
        assert(GLuint(got) == expected);
    };
    check(GL_VERTEX_ARRAY_BINDING, vao);
    check(GL_ARRAY_BUFFER_BINDING, buffers[0]);
    check(GL_ELEMENT_ARRAY_BUFFER_BINDING, buffers[1]);
    check(GL_COPY_WRITE_BUFFER_BINDING, buffers[2]);
    assert(bool(glIsEnabled(GL_PRIMITIVE_RESTART_FIXED_INDEX)) == prior_restart);
    assert(glGetError() == GL_NO_ERROR);
}

void setup() {
    program = glCreateProgram();
    auto attach = [](GLenum kind, const char* source) {
        GLuint shader = glCreateShader(kind);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);
    };
    attach(GL_VERTEX_SHADER, R"(#version 320 es
        layout(location=0) in vec2 p;
        uniform highp float shade;
        out highp vec3 tint;
        void main() {
            tint = vec3(float(gl_VertexID%71)/71., float(gl_VertexID%31)/31., shade);
            gl_Position = vec4(p,0,1);
        })");
    attach(GL_FRAGMENT_SHADER, R"(#version 320 es
        precision highp float; in highp vec3 tint; out vec4 color;
        void main() {color = vec4(tint,0.625);})");
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    assert(ok);
    glUseProgram(program);
    shade = glGetUniformLocation(program, "shade");
    assert(shade != -1);
    GLuint fbo, tex;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, side, side);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, side, side);
    glDisable(GL_DITHER);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(3, buffers);
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Position), nullptr);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
    const GLuint quads[] = {0,1,2,0,2,3};
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof quads, quads, GL_STATIC_DRAW);
    glBindBuffer(GL_COPY_WRITE_BUFFER, buffers[2]);
    verify_state();
}

// Mixed odd/even lengths, separated or overlapping and alpha blended. Even
// and odd pieces use opposite winding. Move the positions between passes and
// exercise a base beyond the 16-bit range used for the relative indices.
void compare(GLenum mode, bool overlap, GLenum cull, bool moved) {
    std::vector<Position> vertices(moved ? 72021 : 19);
    std::vector<GLint> first;
    std::vector<GLsizei> count;
    for (int i = 0; i < batches * pieces; ++i) {
        int n = 4 + i % 7;
        first.push_back(GLint(vertices.size()));
        count.push_back(n);
        const float shift = moved ? 0.456f * (i % 7 - 3) : 0;
        auto add = [&](float x, float y) {
            float cx = overlap ? 100 + 9*(i%32) : 8 + 16*(i%32);
            float cy = overlap ? 100 + 9*(i/32) : 8 + 16*(i/32);
            vertices.push_back({(cx + x + shift)/256 - 1, (cy + ((i&1) ? -y : y) + shift*.7f)/256 - 1});
        };
        if (mode == GL_TRIANGLE_FAN) {
            add(0, 0);
            for (int j = 1; j < n; ++j) {
                float a = (j-1)*6.2831853f/(n-1);
                add(7*std::cos(a), 7*std::sin(a));
            }
        } else {
            for (int j = 0; j < n; ++j)
                add(-7.f + 14.f*j/(n-1), (j&1) ? 6.15f : -6.32f);
        }
    }
    glBufferData(GL_ARRAY_BUFFER, vertices.size()*sizeof(Position), vertices.data(), GL_STREAM_DRAW);
    if (overlap) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (cull) { glEnable(GL_CULL_FACE); glCullFace(cull); } else glDisable(GL_CULL_FACE);
    std::vector<unsigned char> ref(side*side*4), got(ref.size());
    for (bool enabled : {false, true}) {
        tls_gles_restart(enabled);
        glClear(GL_COLOR_BUFFER_BIT);
        const auto a = tls_gles_draw_stats();
        arrays = indexed = indices = 0;
        for (int i = 0; i < batches; ++i) {
            glUniform1f(shade, 0.25f + float(i)/48.f);
            glMultiDrawArrays(mode, first.data() + i*pieces, count.data() + i*pieces, pieces);
        }
        const auto b = tls_gles_draw_stats();
        assert(b.groups - a.groups == batches && b.pieces - a.pieces == batches*pieces);
        assert(b.stripPieces - a.stripPieces == (mode == GL_TRIANGLE_STRIP ? batches*pieces : 0));
        assert(b.fanPieces - a.fanPieces == (mode == GL_TRIANGLE_FAN ? batches*pieces : 0));
        assert(b.legacyCalls - a.legacyCalls == batches*pieces);
        assert(b.calls - a.calls == arrays + indexed);
        assert(arrays == (enabled ? 0u : batches*pieces));
        assert(indexed == (enabled ? batches : 0u));
        assert(b.restartGroups - a.restartGroups == indexed && b.restartCalls - a.restartCalls == indexed);
        assert(b.restartPieces - a.restartPieces == indexed*pieces);
        assert(b.restartIndices - a.restartIndices == indices);
        glReadPixels(0, 0, side, side, GL_RGBA, GL_UNSIGNED_BYTE, enabled ? got.data() : ref.data());
        verify_state();
    }
    assert(std::count_if(ref.begin(), ref.end(), [](auto c){return c != 0;}) > 1000);
    assert(got == ref);
}

// Called after compare(..., moved=true). The unused leading 72,021 vertices
// are valid and let us exercise the limit without crossing the VBO's end.
void boundary(int left, int right, int skip, bool expect_restart) {
    GLint first[] = {19, 19 + left + skip};
    GLsizei counts[] = {left, right};
    const auto a = tls_gles_draw_stats();
    arrays = indexed = indices = 0;
    glMultiDrawArrays(GL_TRIANGLE_STRIP, first, counts, 2);
    const auto b = tls_gles_draw_stats();
    assert(arrays == (expect_restart ? 0u : 2u) && indexed == unsigned(expect_restart));
    assert(b.restartCalls - a.restartCalls == indexed);
    assert(b.calls - a.calls == arrays + indexed && b.legacyCalls - a.legacyCalls == 2);
    assert(b.fallbackGroups - a.fallbackGroups == !expect_restart);
    assert(b.fallbackCalls - a.fallbackCalls == arrays);
    assert(indices == (expect_restart ? unsigned(left + right + 1) : 0u));
    verify_state();
}

void rollover() {
    // Two 65,536-index runs fill each page. Keep each layout distinct to
    // avoid matching the most recently cached runs in the same page.
    assert(tls_gles_restart_start(vao, buffers[1]));
    polls = 0;
    tls_gles_take_stream_stats();
    for (int i = 0; i < 8; ++i) boundary(10000+i, 55535-i, 0, true);
    assert(polls == 0 && tls_gles_take_stream_stats().bytes == (1u<<20));
    forced = GL_TIMEOUT_EXPIRED;
    boundary(10008, 55527, 0, false);
    boundary(10007, 55528, 0, false); // even a cached layout is on a sealed page
    assert(polls == 2 && !tls_gles_take_stream_stats().bytes);
    forced = 0;
    glFinish(); // make completion deterministic before the next zero-time poll
    boundary(10008, 55527, 0, true);
    boundary(10008, 55527, 0, true); // same layout, no new index upload
    assert(polls == 3 && tls_gles_take_stream_stats().bytes == (1u<<17));
    boundary(10009, 55526, 0, true);
    forced = GL_WAIT_FAILED;
    boundary(10010, 55525, 0, false);
    forced = 0;
    boundary(4, 4, 0, false); // failed poll disables this buffer
    assert(polls == 4);
    tls_gles_restart_stop();
}
} // namespace

int main() {
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(d, nullptr, nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    EGLConfig cfg;
    EGLint n;
    assert(eglChooseConfig(d, attrs, &cfg, 1, &n) && n);
    EGLContext ctx = eglCreateContext(d, cfg, EGL_NO_CONTEXT, version);
    assert(ctx && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx));
    setup();
    tls_gles_batch(true);
    tls_gles_restart(true);
    assert(tls_gles_restart_start(vao, buffers[1]));
    verify_state();
    for (auto mode : {GL_TRIANGLE_STRIP, GL_TRIANGLE_FAN, GL_LINE_STRIP})
        for (auto cull : {GL_NONE, GL_FRONT, GL_BACK})
            for (bool overlap : {false,true})
                for (bool moved : {false,true})
                    if (mode != GL_LINE_STRIP || cull == GL_NONE) compare(mode, overlap, cull, moved);
    boundary(4, 4, 0, true);
    boundary(4, 4, 1, false); // not contiguous
    boundary(2, 4, 0, false); // incomplete piece
    boundary(32768, 32767, 0, true);
    boundary(32768, 32768, 0, false); // 0xffff belongs to the delimiter
    tls_gles_batch(false);
    boundary(4, 4, 0, false);
    tls_gles_batch(true);
    tls_gles_restart_stop();
    tls_gles_restart_stop();
    boundary(4, 4, 0, false);
    rollover();
    tls_gles_stream(true);
    rollover();
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    prior_restart = true;
    assert(tls_gles_restart_start(vao, buffers[1]));
    compare(GL_TRIANGLE_STRIP, false, GL_BACK, true);
    tls_gles_restart_stop();
    verify_state();
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, ctx);
    eglTerminate(d);
    std::puts("PASS   Primitive restart matches individual draws, 1024 calls to 32 in the synthetic scene");
}

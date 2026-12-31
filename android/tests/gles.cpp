// Exercise the Android adapter in the host shader test's ES 3.2 context.
#include "gles.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <stdexcept>

namespace {
GLint value(GLenum name) {
    GLint result = -1;
    glGetIntegerv(name, &result);
    return result;
}
#define REQUIRE(expr)                                                                                                  \
    do {                                                                                                               \
        if (!(expr)) throw std::runtime_error("ES adapter: " #expr);                                                   \
    } while (false)

// Draw single-pixel points to expose stale vertex positions and uniform
// values. The two buffers wrap four times before any pixels are read back.
void test_stream_draws() {
    constexpr unsigned width = 32, count = width * width, capacity = 256;
    constexpr auto flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    GLuint program = glCreateProgram(), fbo, tex, vao;
    auto attach = [&](GLenum type, const char* code) {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &code, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);
    };
    attach(GL_VERTEX_SHADER, "#version 320 es\nlayout(location=0) in vec2 p;"
                             "void main(){gl_Position=vec4(p,0,1); gl_PointSize=1.0;}");
    attach(GL_FRAGMENT_SHADER, "#version 320 es\nprecision highp float;"
                               "layout(std140,binding=1) uniform Paint { vec4 color; };"
                               "out vec4 pixel; void main(){ pixel=color; }");
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    REQUIRE(linked);
    glUseProgram(program);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, width, width);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    REQUIRE(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, width, width);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glDisable(GL_DITHER);
    const unsigned step = std::max(16, value(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT));
    for (bool accelerated : {false, true}) {
        tls_gles_stream(accelerated);
        tls_gles_take_stream_stats();
        GLuint bufs[2];
        glGenBuffers(2, bufs);
        auto make = [&](GLuint id, unsigned stride) {
            glNamedBufferStorage(id, stride * capacity, nullptr, flags);
            auto* ptr = static_cast<uint8_t*>(glMapNamedBufferRange(id, 0, stride * capacity, flags));
            REQUIRE(ptr);
            return ptr;
        };
        auto* positions = make(bufs[0], 8);
        auto* colors = make(bufs[1], step);
        glBindBuffer(GL_ARRAY_BUFFER, bufs[0]);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
        glEnableVertexAttribArray(0);
        const GLfloat clear[4]{};
        glClearBufferfv(GL_COLOR, 0, clear);
        GLsync fences[4]{};
        for (unsigned i = 0; i < count; ++i) {
            const unsigned slot = i % capacity, quarter = slot / (capacity / 4);
            if (slot % (capacity / 4) == 0 && fences[quarter]) {
                auto result = glClientWaitSync(fences[quarter], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
                REQUIRE(result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED);
                glDeleteSync(fences[quarter]);
                fences[quarter] = nullptr;
            }
            const float xy[] = {(2.f * (i % width) + 1) / width - 1, (2.f * (i / width) + 1) / width - 1};
            const float color[] = {float(i % width) / 255, float(i / width) / 255, 1.f, 1.f};
            std::memcpy(positions + slot * 8, xy, sizeof xy);
            std::memcpy(colors + slot * step, color, sizeof color);
            tls_gles_upload_fenced(bufs[0], slot * 8, sizeof xy);
            tls_gles_upload_fenced(bufs[1], slot * step, sizeof color);
            tls_gles_bind_uniform(1, bufs[1], slot * step, sizeof color);
            glDrawArrays(GL_POINTS, slot, 1);
            if ((slot + 1) % (capacity / 4) == 0)
                fences[quarter] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        }
        std::array<uint8_t, count * 4> pixels{};
        glReadPixels(0, 0, width, width, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        for (unsigned i = 0; i < count; ++i) {
            REQUIRE(pixels[4*i] == i % width && pixels[4*i+1] == i / width);
            REQUIRE(pixels[4*i+2] == 255 && pixels[4*i+3] == 255);
        }
        for (auto f : fences) glDeleteSync(f);
        auto stats = tls_gles_take_stream_stats();
        REQUIRE(stats.direct + stats.mapped + stats.staged == 2 * count);
        REQUIRE(stats.binds == count && stats.bytes == count * 24);
        if (!accelerated) REQUIRE(stats.staged == 2 * count);
        else if (const auto* expect = std::getenv("TLS_EXPECT_COHERENT"))
            REQUIRE((*expect == '1' ? stats.direct : stats.mapped) == 2 * count);
        std::printf("PASS   1024 draws with 4 ring passes, writes: %llu direct %llu range %llu staged\n",
                    (unsigned long long)stats.direct, (unsigned long long)stats.mapped, (unsigned long long)stats.staged);
        REQUIRE(glUnmapNamedBuffer(bufs[0]));
        REQUIRE(glUnmapNamedBuffer(bufs[1]));
        glDeleteBuffers(2, bufs);
        REQUIRE(glGetError() == GL_NO_ERROR);
    }
    tls_gles_stream(false);
    glUseProgram(0);
    glDeleteProgram(program);
    glDeleteVertexArrays(1, &vao);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

void test_batch() {
    std::puts("ES multi-piece draws and strip boundaries");
    GLuint program = glCreateProgram();
    auto attach = [&](GLenum type, const char* source) {
        GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);
    };
    attach(GL_VERTEX_SHADER, "#version 320 es\nlayout(location=0) in vec2 p;"
                             "void main(){gl_Position=vec4(p,0,1);}");
    attach(GL_FRAGMENT_SHADER, "#version 320 es\nprecision highp float;out vec4 c;"
                               "void main(){c=vec4(1,1,1,1);}");
    glLinkProgram(program);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    REQUIRE(linked);
    glUseProgram(program);
    GLuint fbo, tex, vao, buffers[2];
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 16, 16);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    REQUIRE(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glViewport(0, 0, 16, 16);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(2, buffers);
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    // Two separated rectangles, padded at the beginning for nonzero base
    // vertices. Joining the strips incorrectly would fill in their gap.
    const GLfloat xy[] = {0,0,  -1,-1, -.5,-1, -1,1, -.5,1,   .5,-1, 1,-1, .5,1, 1,1, 1,1};
    glBufferData(GL_ARRAY_BUFFER, sizeof xy, xy, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
    const GLuint indices[] = {0,1,2,0,2,3, 4,5,6,4,6,7};
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof indices, indices, GL_STATIC_DRAW);
    auto compare = [&](auto draw, unsigned calls) {
        std::array<unsigned char, 16*16*4> ref{}, got{};
        for (bool enable : {false, true}) {
            tls_gles_batch(enable);
            const GLfloat black[4]{};
            glClearBufferfv(GL_COLOR, 0, black);
            const auto before = tls_gles_draw_stats();
            draw();
            const auto after = tls_gles_draw_stats();
            REQUIRE(after.pieces - before.pieces == 2);
            REQUIRE(after.calls - before.calls == (enable ? calls : 2));
            glReadPixels(0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, enable ? got.data() : ref.data());
            REQUIRE(glGetError() == GL_NO_ERROR);
        }
        REQUIRE(std::count(ref.begin(), ref.end(), 255) > 0);
        REQUIRE(ref == got);
    };
    bool ext = false;
    for (int i = 0, n = value(GL_NUM_EXTENSIONS); i < n; ++i)
        if (!std::strcmp((const char*)glGetStringi(GL_EXTENSIONS, i), "GL_EXT_multi_draw_arrays")) ext = true;
    if (const char* expected = std::getenv("TLS_EXPECT_MULTIDRAW")) REQUIRE(ext == (*expected == '1'));
    const GLint first[] = {1,5}, split[] = {1,6}, triangle[] = {1,4};
    const GLsizei four[] = {4,4}, three[] = {3,3}, six[] = {6,6}, odd[] = {5,4};
    compare([&] { glMultiDrawArrays(GL_TRIANGLES, triangle, three, 2); }, 1);
    compare([&] { glMultiDrawArrays(GL_LINES, first, four, 2); }, 1);
    compare([&] { glMultiDrawArrays(GL_TRIANGLES, first, four, 2); }, ext ? 1 : 2);
    compare([&] { glMultiDrawArrays(GL_TRIANGLE_STRIP, first, four, 2); }, ext ? 1 : 2);
    compare([&] { glMultiDrawArrays(GL_TRIANGLE_STRIP, split, odd, 2); }, ext ? 1 : 2);
    compare([&] { glMultiDrawArrays(GL_TRIANGLE_FAN, first, four, 2); }, ext ? 1 : 2);
    const void* offsets[] = {nullptr, nullptr};
    compare([&] { glMultiDrawElementsBaseVertex(GL_TRIANGLES, six, GL_UNSIGNED_INT, offsets, 2, first); }, 1);
    compare([&] { glMultiDrawElementsBaseVertex(GL_TRIANGLES, six, GL_UNSIGNED_INT, offsets, 2, split); }, 2);
    glUseProgram(0);
    glDeleteProgram(program);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(2, buffers);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    REQUIRE(glGetError() == GL_NO_ERROR);
}
} // namespace

void test_adapter() {
    test_batch();
    test_stream_draws();
    std::puts("ES bindings, staged uploads, framebuffer and depth readback");
    // Bind unrelated objects on purpose. Named operations must preserve them.
    GLuint tex[4], fb[4], bufs[5], va[2];
    glCreateTextures(GL_TEXTURE_2D, 4, tex);
    glCreateFramebuffers(4, fb);
    glCreateVertexArrays(2, va);
    glCreateBuffers(5, bufs);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb[1]);
    glBindVertexArray(va[0]);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    glBindBuffer(GL_COPY_WRITE_BUFFER, bufs[0]);
    glBindBuffer(GL_COPY_READ_BUFFER, bufs[1]);
    REQUIRE(glGetError() == GL_NO_ERROR);
    auto state = [&] {
        REQUIRE(glGetError() == GL_NO_ERROR);
        REQUIRE(value(GL_ACTIVE_TEXTURE) == GL_TEXTURE3);
        REQUIRE(value(GL_TEXTURE_BINDING_2D) == (int)tex[0]);
        REQUIRE(value(GL_VERTEX_ARRAY_BINDING) == (int)va[0]);
        REQUIRE(value(GL_READ_FRAMEBUFFER_BINDING) == (int)fb[0]);
        REQUIRE(value(GL_DRAW_FRAMEBUFFER_BINDING) == (int)fb[1]);
        REQUIRE(value(GL_COPY_WRITE_BUFFER_BINDING) == (int)bufs[0]);
        REQUIRE(value(GL_COPY_READ_BUFFER_BINDING) == (int)bufs[1]);
    };
    glBindTextureUnit(2, tex[1]);
    glTextureStorage2D(tex[1], 3, GL_RGBA8, 16, 16);
    glTextureStorage2D(tex[2], 1, GL_RGBA8, 16, 16);
    glTextureStorage2D(tex[3], 1, GL_DEPTH_COMPONENT32F, 16, 16);
    glTextureParameteri(tex[1], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    std::array<unsigned char, 1024> px, copy;
    px.fill(123);
    glTextureSubImage2D(tex[1], 0, 0, 0, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glGenerateTextureMipmap(tex[1]);
    glNamedFramebufferTexture(fb[2], GL_COLOR_ATTACHMENT0, tex[1], 0);
    glNamedFramebufferTexture(fb[3], GL_COLOR_ATTACHMENT0, tex[2], 0);
    glNamedFramebufferTexture(fb[3], GL_DEPTH_ATTACHMENT, tex[3], 0);
    REQUIRE(glCheckNamedFramebufferStatus(fb[2], GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    REQUIRE(glCheckNamedFramebufferStatus(fb[3], GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glBlitNamedFramebuffer(fb[2], fb[3], 0, 0, 16, 16, 0, 0, 16, 16, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glGetTextureImage(tex[2], 0, GL_RGBA, GL_UNSIGNED_BYTE, copy.size(), copy.data());
    state();
    REQUIRE(copy == px);
    // The luminance detector requests a mip level at an offset into a PBO.
    glNamedBufferStorage(bufs[2], 256, nullptr, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, bufs[2]);
    glGetTextureImage(tex[1], 2, GL_RGBA, GL_UNSIGNED_BYTE, 64, (void*)64);
    REQUIRE(value(GL_PIXEL_PACK_BUFFER_BINDING) == (int)bufs[2]);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    copy.fill(0);
    glGetNamedBufferSubData(bufs[2], 64, 64, copy.data());
    state();
    REQUIRE(std::equal(copy.begin(), copy.begin() + 64, px.begin()) && !copy[64]);
    // A GPU-side read must see the same bytes on either path. Start with
    // staging, then opt in for a new object while the first is still live.
    constexpr GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    glNamedBufferStorage(bufs[3], 1024, nullptr, flags);
    unsigned char* src = static_cast<unsigned char*>(glMapNamedBufferRange(bufs[3], 0, 1024, flags));
    REQUIRE(src);
    std::memcpy(src + 256, px.data(), 256);
    tls_gles_upload(bufs[3], 256, 256);
    state();
    glGetNamedBufferSubData(bufs[3], 256, 256, copy.data());
    REQUIRE(std::memcmp(copy.data(), px.data(), 256) == 0);
    // Readback must leave the CPU ring writable and the GPU buffer unmapped.
    std::memset(src + 256, 42, 256);
    tls_gles_upload(bufs[3], 256, 256);
    glGetNamedBufferSubData(bufs[3], 256, 256, copy.data());
    REQUIRE(std::all_of(copy.begin(), copy.begin() + 256, [](unsigned char x) { return x == 42; }));
    state();
    auto mapped = [&](GLuint id) {
        GLint result = GL_FALSE;
        glBindBuffer(GL_COPY_WRITE_BUFFER, id);
        glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_MAPPED, &result);
        glBindBuffer(GL_COPY_WRITE_BUFFER, bufs[0]);
        return result == GL_TRUE;
    };
    REQUIRE(!mapped(bufs[3]));
    tls_gles_stream(true);
    glNamedBufferStorage(bufs[4], 1024, nullptr, flags);
    REQUIRE(!glMapNamedBufferRange(bufs[4], 768, 512, flags)); // bounds
    auto* fast = static_cast<unsigned char*>(glMapNamedBufferRange(bufs[4], 128, 640, flags));
    REQUIRE(fast);
    bool direct = mapped(bufs[4]);
    std::puts(direct ? "ES coherent mapped ring" : "ES coherent request fell back to staging");
    if (const auto* expect = std::getenv("TLS_EXPECT_COHERENT")) REQUIRE(direct == (*expect == '1'));
    for (auto v : {71, 151}) {
        std::memset(fast + 128, v, 256);
        tls_gles_upload(bufs[4], 256, 256);
        // Copy into a separate mutable object, then read it. This also
        // verifies GPU visibility when the ring is persistently mapped.
        glBindBuffer(GL_COPY_READ_BUFFER, bufs[4]);
        glBindBuffer(GL_COPY_WRITE_BUFFER, bufs[2]);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 256, 0, 256);
        glBindBuffer(GL_COPY_READ_BUFFER, bufs[1]);
        glBindBuffer(GL_COPY_WRITE_BUFFER, bufs[0]);
        glGetNamedBufferSubData(bufs[2], 0, 256, copy.data());
        REQUIRE(std::all_of(copy.begin(), copy.begin() + 256, [v](unsigned char x) { return x == v; }));
        copy.fill(0);
        glGetNamedBufferSubData(bufs[4], 256, 256, copy.data());
        REQUIRE(std::all_of(copy.begin(), copy.begin() + 256, [v](unsigned char x) { return x == v; }));
        REQUIRE(mapped(bufs[4]) == direct);
        state();
    }
    tls_gles_stream(false);
    glVertexArrayVertexBuffer(va[1], 0, bufs[3], 0, 16);
    glVertexArrayElementBuffer(va[1], bufs[4]);
    glEnableVertexArrayAttrib(va[1], 0);
    glVertexArrayAttribFormat(va[1], 0, 3, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribIFormat(va[1], 1, 4, GL_UNSIGNED_BYTE, 12);
    glVertexArrayAttribBinding(va[1], 1, 0);
    state();
    // Read a partial viewport whose size is not a multiple of the workgroup.
    glViewportIndexedf(0, 0.5f, 1.2f, 8.2f, 10.4f);
    glBindFramebuffer(GL_FRAMEBUFFER, fb[3]);
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(1, 2, 3, 4);
    glClearDepth(0.25);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    REQUIRE(glGetError() == GL_NO_ERROR);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb[0]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb[1]);
    glBindBufferRange(GL_SHADER_STORAGE_BUFFER, 0, bufs[4], 256, 256);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bufs[3]);
    GLuint sampler;
    glCreateSamplers(1, &sampler);
    glBindSampler(0, sampler);
    glBindTextureUnit(0, tex[2]);
    float zbuf[13 * 11] = {};
    REQUIRE(tls_gles_read_depth(tex[3], 13, 11, zbuf));
    state();
    for (int y = 0; y < 11; ++y) {
        for (int x = 0; x < 13; ++x) {
            float desired = x >= 1 && x < 4 && y >= 2 && y < 6 ? 0.25f : 0.5f;
            REQUIRE(zbuf[y * 13 + x] == desired);
        }
    }
    GLint bind = -1;
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, 0, &bind);
    REQUIRE(bind == (int)bufs[4]);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_START, 0, &bind);
    REQUIRE(bind == 256);
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_SIZE, 0, &bind);
    REQUIRE(bind == 256);
    REQUIRE(value(GL_SHADER_STORAGE_BUFFER_BINDING) == (int)bufs[3]);
    glActiveTexture(GL_TEXTURE0);
    REQUIRE(value(GL_TEXTURE_BINDING_2D) == (int)tex[2]);
    REQUIRE(value(GL_SAMPLER_BINDING) == (int)sampler);
    glDeleteSamplers(1, &sampler);
    glActiveTexture(GL_TEXTURE3);
    REQUIRE(glUnmapNamedBuffer(bufs[3]));
    REQUIRE(glUnmapNamedBuffer(bufs[4]));
    REQUIRE(!mapped(bufs[4]));
    state();
    glDeleteBuffers(5, bufs);
    glDeleteVertexArrays(2, va);
    glDeleteFramebuffers(4, fb);
    glDeleteTextures(4, tex);
    REQUIRE(glGetError() == GL_NO_ERROR);
}

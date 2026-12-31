// Exercise one-shot tracing on the same host ES 3.2 context as the renderer.
#include "pixel_trace.h"
#include <cstdio>
#include <stdexcept>
#include <thread>

namespace {
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("Pixel trace: " #expr); } while (false)

GLint state(GLenum name) {
    GLint value = -1;
    glGetIntegerv(name, &value);
    return value;
}
} // namespace

void test_pixel_trace() {
    CHECK(glGetError() == GL_NO_ERROR);
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    const GLint active = state(GL_ACTIVE_TEXTURE);
    glActiveTexture(GL_TEXTURE3);
    const GLint texture = state(GL_TEXTURE_BINDING_2D);
    const GLint read = state(GL_READ_FRAMEBUFFER_BINDING), draw = state(GL_DRAW_FRAMEBUFFER_BINDING);
    const GLint program = state(GL_CURRENT_PROGRAM), vertex = state(GL_VERTEX_ARRAY_BINDING);
    const GLint pack = state(GL_PIXEL_PACK_BUFFER_BINDING), alignment = state(GL_PACK_ALIGNMENT);
    const GLint row = state(GL_PACK_ROW_LENGTH), skip = state(GL_PACK_SKIP_ROWS), col = state(GL_PACK_SKIP_PIXELS);
    const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLint box[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glDisable(GL_SCISSOR_TEST);

    GLuint textures[2], fbo, pbo, vao;
    glGenTextures(2, textures);
    const GLuint efb = textures[0];
    glBindTexture(GL_TEXTURE_2D, efb);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 24, 20);
    glBindTexture(GL_TEXTURE_2D, textures[1]);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, efb, 0);
    CHECK(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, 64, nullptr, GL_STREAM_READ);
    glPixelStorei(GL_PACK_ALIGNMENT, 8);
    glPixelStorei(GL_PACK_ROW_LENGTH, 17);
    glPixelStorei(GL_PACK_SKIP_ROWS, 2);
    glPixelStorei(GL_PACK_SKIP_PIXELS, 3);
    GLuint painter = glCreateProgram();
    auto attach = [&](GLenum kind, const char* src) {
        GLuint shader = glCreateShader(kind);
        glShaderSource(shader, 1, &src, nullptr);
        glCompileShader(shader);
        glAttachShader(painter, shader);
        glDeleteShader(shader);
    };
    attach(GL_VERTEX_SHADER, "#version 320 es\nvoid main(){"
           "gl_Position=vec4(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0.,1.);}");
    attach(GL_FRAGMENT_SHADER, "#version 320 es\nprecision highp float; out vec4 c;"
           "void main(){c=vec4(0,0,1,1);}");
    glLinkProgram(painter);
    GLint ok;
    glGetProgramiv(painter, GL_LINK_STATUS, &ok);
    CHECK(ok);
    glUseProgram(painter);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glViewport(0, 0, 24, 20);
    auto check_state = [&] {
        CHECK(state(GL_TEXTURE_BINDING_2D) == GLint(textures[1]));
        CHECK(state(GL_ACTIVE_TEXTURE) == GL_TEXTURE3);
        CHECK(state(GL_PIXEL_PACK_BUFFER_BINDING) == GLint(pbo));
        CHECK(state(GL_PACK_ALIGNMENT) == 8 && state(GL_PACK_ROW_LENGTH) == 17);
        CHECK(state(GL_PACK_SKIP_ROWS) == 2 && state(GL_PACK_SKIP_PIXELS) == 3);
        CHECK(state(GL_DRAW_FRAMEBUFFER_BINDING) == GLint(fbo));
        CHECK(state(GL_READ_FRAMEBUFFER_BINDING) == read);
        CHECK(state(GL_CURRENT_PROGRAM) == GLint(painter));
        CHECK(glGetError() == GL_NO_ERROR);
    };

    uint32_t bp[256]{}, xf[0x1058]{};
    bp[0] = 2 << 10;
    bp[0x41] = 0x309;
    bp[0x42] = 0x1FE;
    bp[0x28] = 0x45; // first stage reads texture unit 5
    bp[0xA9] = 63 | (31 << 10) | (6 << 20);
    // Disabled hooks do no GL work and can run without any draw metadata.
    tls_trace_draw(0, nullptr, nullptr, 0, 0);
    tls_trace_clear(0);
    tls_trace_frame(0, 0, 0, 0, 0);
    CHECK(tls_trace_report().empty());
    const GLfloat white[] = {1,1,1,1}, gray[] = {.4f,.4f,.4f,1};
    glClearBufferfv(GL_COLOR, 0, gray);
    auto frame = [&] { tls_trace_frame(efb, 4, 2, 16, 12); };
    std::thread ui([] { tls_trace_request(.25f, .75f); });
    ui.join();
    frame();
    CHECK(tls_trace_report().empty());
    glClearBufferfv(GL_COLOR, 0, white);
    tls_trace_clear(efb);
    glEnable(GL_SCISSOR_TEST);
    glScissor(9, 11, 1, 1); // one texel to the right of the tap
    glDrawArrays(GL_TRIANGLES, 0, 3);
    tls_trace_draw(efb, bp, xf, 0, painter);
    // Repeat unchanged to cross a row of the history atlas.
    for (int i = 0; i < 70; ++i) tls_trace_draw(efb, bp, xf, 0, painter+1);
    check_state();
    frame();
    check_state();
    auto result = tls_trace_report();
    CHECK(result.find("tap (8,11) FFFFFFFF  sampled (9,11) 0000FFFF") != std::string::npos);
    CHECK(result.find("71 draws") != std::string::npos);
    CHECK(result.find("Clear  FFFFFFFF") != std::string::npos);
    CHECK(result.find("Candidate draw 1 program " + std::to_string(painter)) != std::string::npos);
    CHECK(result.find("GX words 00000000 00000800") != std::string::npos);
    CHECK(result.find("Perspective  T5 64x32 F6") != std::string::npos);
    CHECK(result.find("TEV 3 Z 0 blend 309 DA 1FE") != std::string::npos);
    CHECK(result.find("D2 P") == std::string::npos);
    frame();
    CHECK(tls_trace_report() == result);

    // Preserve the 3-D source even if an intermediate clear and a 2-D
    // post-processing pass both touch the pixel afterwards.
    tls_trace_request(.32f, .75f);
    frame();
    glClearBufferfv(GL_COLOR, 0, white);
    tls_trace_clear(efb);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    tls_trace_draw(efb, bp, xf, 0, painter);
    glClearBufferfv(GL_COLOR, 0, white);
    tls_trace_clear(efb);
    xf[0x1026] = 1;
    glDrawArrays(GL_TRIANGLES, 0, 3);
    tls_trace_draw(efb, bp, xf, 0, painter);
    xf[0x1026] = 0;
    frame();
    result = tls_trace_report();
    CHECK(result.find("Candidate draw 2 ") != std::string::npos);
    CHECK(result.find("Surface draw 1 ") != std::string::npos);
    CHECK(result.find("RGB Original") != std::string::npos);
    CHECK(result.find("RGB Precise") != std::string::npos);

    tls_trace_request(0, 0);
    frame();
    tls_trace_request(1, 1); // newer request supersedes the in-flight one
    frame();
    CHECK(tls_trace_report().empty());
    glScissor(19, 13, 1, 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    tls_trace_draw(efb, bp, xf, 0, painter);
    frame();
    CHECK(tls_trace_report().find("tap (19,13) 0000FFFF") != std::string::npos);

    tls_trace_request(0, 0);
    tls_trace_frame(efb, 0, 0, 1, 1);
    tls_trace_frame(efb, 0, 0, 1, 1);
    CHECK(tls_trace_report().find("0 changes") != std::string::npos);
    tls_trace_request(.5f, .5f);
    tls_trace_frame(efb, 1, 1, 24, 20);
    CHECK(tls_trace_report().find("unavailable") != std::string::npos);

    // Exceed the history capacity. The final tile still holds the real
    // output and the report must disclose the gap in its draw history.
    tls_trace_request(1, 1);
    frame();
    for (unsigned i = 0; i < 4100; ++i) {
        if (i < 64 || i == 4099)
            glClearBufferfv(GL_COLOR, 0, i == 4099 || !(i & 1) ? gray : white);
        tls_trace_draw(efb, bp, xf, 0, painter);
    }
    frame();
    result = tls_trace_report();
    CHECK(result.find("history truncated") != std::string::npos);
    CHECK(result.find("outside captured draws") != std::string::npos);
    CHECK(result.size() < 5000);
    check_state();

    glScissor(box[0], box[1], box[2], box[3]);
    if (!scissor) glDisable(GL_SCISSOR_TEST);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glBindVertexArray(vertex);
    glUseProgram(program);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    glPixelStorei(GL_PACK_ALIGNMENT, alignment);
    glPixelStorei(GL_PACK_ROW_LENGTH, row);
    glPixelStorei(GL_PACK_SKIP_ROWS, skip);
    glPixelStorei(GL_PACK_SKIP_PIXELS, col);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(active);
    glDeleteProgram(painter);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &pbo);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, textures);
    CHECK(glGetError() == GL_NO_ERROR);
    std::puts("PASS   GLES pixel history, changed GX shader, pack state and one-shot requests");
}

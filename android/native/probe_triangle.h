// Synthetic GX smoke test shared by the Android probe and host Mesa tests.
// Call once on a freshly created ES context. No disc or window contents needed.
#pragma once
#include "shaders.h"
#include <GLES3/gl32.h>
#include <array>
#include <bit>
#include <cstdint>

void gx_shader_gen(const uint32_t*, const uint32_t*, uint8_t, std::string&, std::string&);

namespace tls_probe {
// A single pixel of synthetic GX geometry. With the desktop Z convention
// the triangle passes at 0.4, fails at 0.1. Without the conversion it
// would land at 0.625. Also exercises the generated uniform block bindings.
inline std::string draw_pixel(GLuint program) {
    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    GLuint fbo, attachments[2], vao;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(2, attachments);
    for (int i = 0; i < 2; ++i) {
        glBindRenderbuffer(GL_RENDERBUFFER, attachments[i]);
        glRenderbufferStorage(GL_RENDERBUFFER, i ? GL_DEPTH_COMPONENT24 : GL_RGBA8, 1, 1);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, i ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                                  GL_RENDERBUFFER, attachments[i]);
    }
    glViewport(0, 0, 1, 1);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    constexpr std::array<uint8_t, 4> color = {32, 64, 192, 255};
    uint32_t regs[3][118 * 4] = {};  // XFMtx, PS, XFRest
    const auto one = std::bit_cast<uint32_t>(1.0f);
    regs[0][0] = regs[0][5] = regs[0][10] = one;
    for (int i = 0; i < 4; ++i) regs[1][i] = color[i];
    regs[2][0x1026 - 0xE80] = 1; // orthographic projection
    regs[2][0x1020 - 0xE80] = regs[2][0x1022 - 0xE80] = one;
    regs[2][0x101F - 0xE80] = std::bit_cast<uint32_t>(4194304.0f); // 2^24 / 4
    GLuint buffers[4];
    glGenBuffers(4, buffers);
    for (GLuint i = 0; i < 3; ++i) {
        glBindBufferBase(GL_UNIFORM_BUFFER, i, buffers[i]);
        glBufferData(GL_UNIFORM_BUFFER, sizeof regs[i], regs[i], GL_STATIC_DRAW);
    }
    const GLfloat positions[] = {-1, -1, 3, -1, -1, 3};
    glBindBuffer(GL_ARRAY_BUFFER, buffers[3]);
    glBufferData(GL_ARRAY_BUFFER, sizeof positions, positions, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glVertexAttribI4ui(10, 0, 0, 0, 0);
    glUseProgram(program);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_DITHER);
    std::string error;
    for (float z : {0.4f, 0.1f}) {
        constexpr GLfloat black[4] = {};
        glClearBufferfv(GL_COLOR, 0, black);
        glClearBufferfv(GL_DEPTH, 0, &z);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        std::array<uint8_t, 4> pixel = {};
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
        if (const GLenum code = glGetError())
            error = "GX readback GL error " + std::to_string(code);
        else if (pixel != (z > 0.25f ? color : std::array<uint8_t, 4>{}))
            error = z > 0.25f ? "GX color or depth mismatch" : "GX depth rejection failed";
        if (!error.empty()) break;
    }
    glUseProgram(0);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_DITHER);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(4, buffers);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(2, attachments);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    return error;
}

inline std::string check_program(const std::string& vs, const std::string& fs, bool draw = false) {
    GLuint program = glCreateProgram();
    if (!program) return "Cannot create GX program";
    std::string error;
    char log[4096] = {};
    GLint ok = 0;
    for (GLenum type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        const bool vertex = type == GL_VERTEX_SHADER;
        const GLuint shader = glCreateShader(type);
        const auto src = tls_gles_shader(vertex ? vs : fs);
        const char* p = src.c_str();
        glShaderSource(shader, 1, &p, nullptr);
        glCompileShader(shader);
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (ok) glAttachShader(program, shader);
        else {
            glGetShaderInfoLog(shader, sizeof log, nullptr, log);
            error = std::string(vertex ? "GX vertex compile failed " : "GX fragment compile failed ") + log;
        }
        glDeleteShader(shader);
        if (!error.empty()) break;
    }
    if (error.empty()) {
        glLinkProgram(program);
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            glGetProgramInfoLog(program, sizeof log, nullptr, log);
            error = std::string("GX link failed ") + log;
        } else if (draw) error = draw_pixel(program);
    }
    glDeleteProgram(program);
    return error;
}
} // namespace tls_probe

inline std::string tls_probe_triangle() {
    uint32_t bp[256] = {}, xf[0x1058] = {};
    bp[0xF3] = 0x3F0000; // pass the alpha test
    bp[0xC0] = 0xFFF0;   // RGB = previous register
    bp[0xC1] = 0xFF80;   // alpha = previous register
    std::string vs, fs;
    gx_shader_gen(bp, xf, 0, vs, fs);
    return tls_probe::check_program(vs, fs, true);
}

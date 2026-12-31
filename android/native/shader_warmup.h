#pragma once
#include "video.h"
#include <GLES3/gl32.h>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

// Called once at renderer startup on the same context that will draw the game.
// Some drivers finish compiling a linked program (even a cached binary) at
// first use. Submit one real triangle per program before entering gameplay.
// The scratch pass must leave the renderer's binding caches valid.
inline unsigned tls_warm_shaders(GLuint standin, const std::unordered_map<std::string, GLuint>& programs) {
    if (!standin && programs.empty()) return 0;

    struct Slot { GLint name; GLint64 start, size; } slots[4]{};
    GLint textures[8], samplers[8], active, draw, renderbuffer, program, vao, array, uniform, viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array);
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &uniform);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glGetIntegerv(GL_VIEWPORT, viewport);
    for (GLuint i = 0; i < 4; ++i) {
        glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, i, &slots[i].name);
        if (slots[i].name) {
            glGetInteger64i_v(GL_UNIFORM_BUFFER_START, i, &slots[i].start);
            glGetInteger64i_v(GL_UNIFORM_BUFFER_SIZE, i, &slots[i].size);
        }
    }
    for (GLuint i = 0; i < 8; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &textures[i]);
        glGetIntegerv(GL_SAMPLER_BINDING, &samplers[i]);
    }
    glActiveTexture(active);
    if (glGetError() != GL_NO_ERROR) return 0;

    GLuint fbo = 0, targets[2]{}, tex = 0, vertices = 0, buffers[5]{};
    glGenFramebuffers(1, &fbo);
    glGenRenderbuffers(2, targets);
    glGenTextures(1, &tex);
    glGenVertexArrays(1, &vertices);
    glGenBuffers(5, buffers);
    unsigned warmed = 0;
    if (glGetError() == GL_NO_ERROR && fbo && targets[0] && targets[1] && tex && vertices &&
        buffers[0] && buffers[1] && buffers[2] && buffers[3] && buffers[4]) {
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glViewport(0, 0, 4, 4);
        // Never sample an image attached to the active draw framebuffer.
        for (GLuint i = 0; i < 8; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, tex);
            glBindSampler(i, 0);
        }
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);

        // Initialise the sampled texel without changing pixel unpack state.
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        const GLfloat white[] = {1.f, 1.f, 1.f, 1.f};
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
            glClearBufferfv(GL_COLOR, 0, white);
        for (int i = 0; i < 2; ++i) {
            glBindRenderbuffer(GL_RENDERBUFFER, targets[i]);
            glRenderbufferStorage(GL_RENDERBUFFER, i ? GL_DEPTH_COMPONENT32F : GL_RGBA8, 4, 4);
            glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, i ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                                      GL_RENDERBUFFER, targets[i]);
        }

        // Match GX's std140 blocks. Use an identity transform with nonzero
        // clip.w so the triangle covers the target. Slot 3 is the stand-in.
        uint32_t regs[4][118 * 4]{};
        const auto one = std::bit_cast<uint32_t>(1.f);
        regs[0][0] = regs[0][5] = regs[0][10] = one;
        regs[1][27 * 4] = 1u << 24;  // u_fogi.x, greater than any 24-bit Z
        regs[1][27 * 4 + 3] = 1;     // u_fogi.w, EFB scale
        regs[1][28 * 4 + 3] = one;   // u_fogf.w, nonzero fog range
        regs[2][0x1026 - 0xe80] = 1;
        regs[2][0x1020 - 0xe80] = regs[2][0x1022 - 0xe80] = one;
        regs[3][2] = 0x3f0000;   // pass both alpha tests
        for (GLuint i = 0; i < 4; ++i) {
            glBindBuffer(GL_UNIFORM_BUFFER, buffers[i]);
            glBufferData(GL_UNIFORM_BUFFER, sizeof regs[i], regs[i], GL_STATIC_DRAW);
            glBindBufferBase(GL_UNIFORM_BUFFER, i, buffers[i]);
        }
        GVtx tri[3]{};
        for (unsigned i = 0; i < 3; ++i) {
            tri[i].pos[0] = i == 1 ? 3.f : -1.f;
            tri[i].pos[1] = i == 2 ? 3.f : -1.f;
            tri[i].nrm[2] = 1.f;
        }
        glBindVertexArray(vertices);
        glBindBuffer(GL_ARRAY_BUFFER, buffers[4]);
        glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
        for (GLuint i = 0; i < 13; ++i) {
            glEnableVertexAttribArray(i);
            const size_t off = i < 4 ? offsetof(GVtx, pos) + i * 12 :
                               i < 6 ? offsetof(GVtx, col) + (i - 4) * 4 :
                               i < 10 ? offsetof(GVtx, tc) + (i - 6) * 16 :
                                        offsetof(GVtx, mtx) + (i - 10) * 4;
            auto ptr = reinterpret_cast<const void*>(off);
            if (i >= 10) glVertexAttribIPointer(i, 4, GL_UNSIGNED_BYTE, sizeof(GVtx), ptr);
            else {
                const bool color = i == 4 || i == 5;
                glVertexAttribPointer(i, i < 4 ? 3 : 4, color ? GL_UNSIGNED_BYTE : GL_FLOAT, color, sizeof(GVtx), ptr);
            }
        }
        const auto status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
        if (glGetError() == GL_NO_ERROR && status == GL_FRAMEBUFFER_COMPLETE) {
            auto submit = [&](GLuint p) {
                if (!p || !glIsProgram(p)) return;
                GLint linked = GL_FALSE;
                glGetProgramiv(p, GL_LINK_STATUS, &linked);
                if (!linked) return;
                glUseProgram(p);
                if (glGetError() != GL_NO_ERROR) return;
                glDrawArrays(GL_TRIANGLES, 0, 3);
                if (glGetError() == GL_NO_ERROR) ++warmed;
            };
            submit(standin);
            for (const auto& entry : programs) if (entry.second != standin) submit(entry.second);
            glFlush();
        }
    }

    glUseProgram(program);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, array);
    for (GLuint i = 0; i < 4; ++i) {
        const auto& s = slots[i];
        if (s.name && s.size > 0) glBindBufferRange(GL_UNIFORM_BUFFER, i, s.name, s.start, s.size);
        else glBindBufferBase(GL_UNIFORM_BUFFER, i, s.name);
    }
    glBindBuffer(GL_UNIFORM_BUFFER, uniform);
    for (GLuint i = 0; i < 8; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glBindSampler(i, samplers[i]);
    }
    glActiveTexture(active);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(2, targets);
    glDeleteTextures(1, &tex);
    glDeleteVertexArrays(1, &vertices);
    glDeleteBuffers(5, buffers);
    return warmed;
}

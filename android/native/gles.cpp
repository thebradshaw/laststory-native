// OpenGL ES 3.2 implementation of the direct-state operations in video.cpp.
#include "gles.h"
#include "texture_stats.h"
#include <EGL/egl.h>
#include <GLES2/gl2ext.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <stdexcept>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <unordered_map>

namespace {
GLuint binding(GLenum name) {
    GLint id = 0;
    glGetIntegerv(name, &id);
    return static_cast<GLuint>(id);
}

// Restore the caller's bindings. The renderer caches them, so leaving a
// temporary binding behind would corrupt later draws without a GL error.
struct VertexArray {
    GLuint saved = binding(GL_VERTEX_ARRAY_BINDING);
    explicit VertexArray(GLuint vao) { glBindVertexArray(vao); }
    ~VertexArray() { glBindVertexArray(saved); }
};
struct Texture {
    GLuint saved = binding(GL_TEXTURE_BINDING_2D);
    explicit Texture(GLuint texture) { glBindTexture(GL_TEXTURE_2D, texture); }
    ~Texture() { glBindTexture(GL_TEXTURE_2D, saved); }
};
struct Framebuffer {
    GLenum target;
    GLuint saved;
    Framebuffer(GLenum point, GLuint fbo)
        : target(point), saved(binding(point == GL_READ_FRAMEBUFFER
                                           ? GL_READ_FRAMEBUFFER_BINDING : GL_DRAW_FRAMEBUFFER_BINDING)) {
        glBindFramebuffer(target, fbo);
    }
    ~Framebuffer() { glBindFramebuffer(target, saved); }
};
struct Buffer {
    // Use a copy binding so neither the current VAO nor the pixel pack
    // buffer is changed. ES gives the binding query and target the same ID.
    GLenum target;
    GLuint saved;
    Buffer(GLenum point, GLuint buffer) : target(point), saved(binding(point)) {
        glBindBuffer(target, buffer);
    }
    ~Buffer() { glBindBuffer(target, saved); }
};

// Vertex and uniform rings are already fenced in quarters in video.cpp.
// Where supported, write directly into persistent coherent mappings. Keep
// PBO readback separate and fall back to staging for unsupported rings.
std::atomic<bool> stream_requested{false};
constexpr GLbitfield write_map = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT;
// Allow glBufferSubData if a large ring is allocated but cannot be mapped.
constexpr GLbitfield storage = write_map | GL_DYNAMIC_STORAGE_BIT_EXT;

// A mapped buffer cannot be mapped again for reading. Copy from its GPU
// storage and read the copy, leaving the live write-only mapping intact.
bool read_coherent(GLuint buffer, GLintptr offset, GLsizeiptr size, void* data) {
    GLuint scratch = 0;
    glGenBuffers(1, &scratch);
    if (!scratch) return false;
    Buffer src(GL_COPY_READ_BUFFER, buffer), dst(GL_COPY_WRITE_BUFFER, scratch);
    glBufferData(GL_COPY_WRITE_BUFFER, size, nullptr, GL_STREAM_READ);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, offset, 0, size);
    bool ok = false;
    if (const void* ptr = glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, size, GL_MAP_READ_BIT)) {
        std::memcpy(data, ptr, size);
        ok = glUnmapBuffer(GL_COPY_WRITE_BUFFER) == GL_TRUE;
    }
    glDeleteBuffers(1, &scratch);
    return ok;
}

bool has_extension(const char* name) {
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (int i = 0; i < n; ++i) {
        auto ext = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, i));
        if (ext && !std::strcmp(ext, name)) return true;
    }
    return false;
}

PFNGLBUFFERSTORAGEEXTPROC streaming_proc() {
    if (!has_extension("GL_EXT_buffer_storage")) return nullptr;
    auto proc = reinterpret_cast<PFNGLBUFFERSTORAGEEXTPROC>(eglGetProcAddress("glBufferStorageEXT"));
    if (!proc) return nullptr;

    // Some mobile drivers expose an entry point without coherent mappings.
    // Check two writes through the device before allocating the large rings.
    GLuint test = 0;
    glGenBuffers(1, &test);
    if (!test) return nullptr;
    Buffer scope(GL_COPY_WRITE_BUFFER, test);
    proc(GL_COPY_WRITE_BUFFER, 64, nullptr, storage);
    bool ok = false;
    if (void* ptr = glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 64, write_map)) {
        ok = true;
        for (unsigned value : {0x12345678u, 0xabcdef01u}) {
            unsigned got = 0;
            std::memcpy(ptr, &value, sizeof(value));
            if (!read_coherent(test, 0, sizeof(got), &got) || got != value) { ok = false; break; }
        }
        if (!glUnmapBuffer(GL_COPY_WRITE_BUFFER)) ok = false;
    }
    glDeleteBuffers(1, &test);
    if (glGetError() != GL_NO_ERROR || !ok) return nullptr;
    return proc;
}

PFNGLBUFFERSTORAGEEXTPROC checked_proc() {
    static thread_local EGLContext checked = EGL_NO_CONTEXT;
    static thread_local PFNGLBUFFERSTORAGEEXTPROC proc = nullptr;
    const EGLContext current = eglGetCurrentContext();
    if (current != checked) {
        checked = current;
        proc = current ? streaming_proc() : nullptr;
        std::fprintf(stderr, "ES rings: %s\n", proc ? "coherent streaming available" : "coherent storage unavailable, trying mapped fallback");
    }
    return proc;
}

// Only the renderer thread writes these three rings.
struct Ring {
    GLintptr offset = 0;
    GLsizeiptr size = 0;
    std::unique_ptr<unsigned char[]> bytes;
    GLsizeiptr capacity = 0;
    bool immutable = false, mapped_fallback = false, mapped_logged = false, can_restore = false;
};
thread_local std::unordered_map<GLuint, Ring> rings;
thread_local TlsStreamStats stream_stats;
using StreamClock = std::chrono::steady_clock;
uint64_t elapsed_ns(StreamClock::time_point from) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(StreamClock::now()-from).count();
}

std::atomic<bool> batch_requested{true};
thread_local TlsDrawStats draw_stats{};

// An EGL loader may return non-null stubs for unsupported extensions.
PFNGLMULTIDRAWARRAYSEXTPROC array_proc() {
    static thread_local EGLContext checked = EGL_NO_CONTEXT;
    static thread_local PFNGLMULTIDRAWARRAYSEXTPROC proc = nullptr;
    const EGLContext current = eglGetCurrentContext();
    if (current != checked) {
        checked = current;
        proc = current && has_extension("GL_EXT_multi_draw_arrays")
             ? reinterpret_cast<PFNGLMULTIDRAWARRAYSEXTPROC>(eglGetProcAddress("glMultiDrawArraysEXT"))
             : nullptr;
        if (proc) std::fprintf(stderr, "ES strips: EXT multi-draw\n");
    }
    return proc;
}

#include "restart.inc"

// A GX list draw can contain multiple runs packed consecutively into the
// vertex ring. Only whole primitives can be joined without making a new
// triangle or line out of vertices from two different pieces.
GLsizei list_size(GLenum mode, const GLint* first, const GLsizei* count, GLsizei n) {
    const int stride = mode == GL_TRIANGLES ? 3 : mode == GL_LINES ? 2 : mode == GL_POINTS ? 1 : 0;
    if (!stride || first[0] < 0) return 0;
    int64_t total = 0;
    for (GLsizei i = 0; i < n; ++i) {
        if (first[i] != first[0] + total || count[i] < 0 || count[i] % stride) return 0;
        total += count[i];
    }
    return total <= std::numeric_limits<GLsizei>::max() ? GLsizei(total) : 0;
}

GLsizei quad_size(const GLsizei* count, const void* const* offsets, GLsizei n, const GLint* bases) {
    // video.cpp reserves the first 16,384 quads of this IBO for a repeating
    // 0,1,2,0,2,3 pattern. The following indices belong to retained meshes.
    constexpr GLsizei max_indices = 0x10000 / 4 * 6;
    if (bases[0] < 0) return 0;
    GLsizei total = 0;
    for (GLsizei i = 0; i < n; ++i) {
        if (offsets[i] || count[i] < 0 || count[i] % 6 || count[i] > max_indices - total ||
            bases[i] != int64_t(bases[0]) + total / 6 * 4) return 0;
        total += count[i];
    }
    return total;
}
} // namespace

void tls_gles_batch(bool enabled) { batch_requested.store(enabled, std::memory_order_relaxed); }
TlsDrawStats tls_gles_draw_stats() { return draw_stats; }
void tls_gles_restart(bool enabled) { restart_requested.store(enabled, std::memory_order_relaxed); }
void tls_gles_restart_stop() {
    if (!restart) return;
    auto& r = *restart;
    if (r.owner == eglGetCurrentContext()) {
        for (auto sync : r.fence) if (sync) glDeleteSync(sync);
        if (r.buffer) {
            if (rings.count(r.buffer)) glUnmapNamedBuffer(r.buffer);
            glDeleteBuffers(1, &r.buffer);
        }
    } else rings.erase(r.buffer);
    restart.reset();
}
bool tls_gles_restart_start(GLuint vao, GLuint restore_ibo) {
    tls_gles_restart_stop();
    if (!batch_requested.load(std::memory_order_relaxed) || array_proc()) return false;
    auto fallback = [] {
        tls_gles_restart_stop();
        std::fprintf(stderr, "ES strips: individual calls\n");
        return false;
    };
    if (!restart_requested.load(std::memory_order_relaxed) || !vao ||
        eglGetCurrentContext() == EGL_NO_CONTEXT || binding(GL_VERTEX_ARRAY_BINDING) != vao ||
        binding(GL_ELEMENT_ARRAY_BUFFER_BINDING) != restore_ibo) return fallback();
    restart.reset(new (std::nothrow) RestartBuffer);
    if (!restart) return fallback();
    auto& r = *restart;
    r.owner = eglGetCurrentContext();
    r.vao = vao;
    r.restore = restore_ibo;
    glGenBuffers(1, &r.buffer);
    if (!r.buffer) return fallback();
    glNamedBufferStorage(r.buffer, r.bytes, nullptr, write_map);
    if (glGetError() != GL_NO_ERROR) return fallback();
    r.indices = static_cast<uint16_t*>(glMapNamedBufferRange(r.buffer, 0, r.bytes, write_map));
    if (!r.indices || glGetError() != GL_NO_ERROR) return fallback();
    std::fprintf(stderr, "ES strips: primitive restart (16-bit)\n");
    return true;
}

void glViewportIndexedf(GLuint, GLfloat x, GLfloat y, GLfloat width, GLfloat height) {
    // ES has one integer viewport. Round edges together for adjacent views.
    GLint left = std::lround(x), bottom = std::lround(y);
    glViewport(left, bottom, std::lround(x + width) - left, std::lround(y + height) - bottom);
}
void glMultiDrawArrays(GLenum mode, const GLint* first, const GLsizei* count, GLsizei n) {
    if (n <= 0) return;
    draw_stats.pieces += n;
    ++draw_stats.groups;
    if (mode == GL_TRIANGLE_STRIP) draw_stats.stripPieces += n;
    if (mode == GL_TRIANGLE_FAN) draw_stats.fanPieces += n;
    if (batch_requested.load(std::memory_order_relaxed)) {
        if (const auto total = list_size(mode, first, count, n)) {
            ++draw_stats.legacyCalls;
            ++draw_stats.calls;
            glDrawArrays(mode, first[0], total);
            return;
        }
        // Thousands of small skinned strips can occur in one frame. Keep
        // each strip's winding and start vertex, including odd-length runs.
        if (auto multi = array_proc()) {
            ++draw_stats.legacyCalls;
            ++draw_stats.calls;
            multi(mode, first, count, n);
            return;
        }
        if (restart && restart_requested.load(std::memory_order_relaxed) &&
            restart->submit(mode, first, count, n)) {
            draw_stats.legacyCalls += n;
            ++draw_stats.calls;
            return;
        }
    }
    ++draw_stats.fallbackGroups;
    draw_stats.fallbackCalls += n;
    draw_stats.legacyCalls += n;
    draw_stats.calls += n;
    for (GLsizei i = 0; i < n; ++i) glDrawArrays(mode, first[i], count[i]);
}
void glMultiDrawElementsBaseVertex(GLenum mode, const GLsizei* count, GLenum type,
                                   const void* const* offsets, GLsizei n, const GLint* bases) {
    if (n <= 0) return;
    draw_stats.pieces += n;
    ++draw_stats.groups;
    if (batch_requested.load(std::memory_order_relaxed) && mode == GL_TRIANGLES && type == GL_UNSIGNED_INT) {
        if (const auto total = quad_size(count, offsets, n, bases)) {
            ++draw_stats.legacyCalls;
            ++draw_stats.calls;
            glDrawElementsBaseVertex(mode, total, type, nullptr, bases[0]);
            return;
        }
    }
    ++draw_stats.fallbackGroups;
    draw_stats.fallbackCalls += n;
    draw_stats.legacyCalls += n;
    draw_stats.calls += n;
    for (GLsizei i = 0; i < n; ++i) glDrawElementsBaseVertex(mode, count[i], type, offsets[i], bases[i]);
}

void glVertexArrayVertexBuffer(GLuint vao, GLuint index, GLuint buffer, GLintptr offset, GLsizei stride) {
    VertexArray scope(vao);
    glBindVertexBuffer(index, buffer, offset, stride);
}
void glVertexArrayElementBuffer(GLuint vao, GLuint buffer) {
    VertexArray scope(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
}
void glEnableVertexArrayAttrib(GLuint vao, GLuint index) {
    VertexArray scope(vao);
    glEnableVertexAttribArray(index);
}
void glVertexArrayAttribFormat(GLuint vao, GLuint index, GLint n, GLenum type, GLboolean norm, GLuint offset) {
    VertexArray scope(vao);
    glVertexAttribFormat(index, n, type, norm, offset);
}
void glVertexArrayAttribIFormat(GLuint vao, GLuint index, GLint n, GLenum type, GLuint offset) {
    VertexArray scope(vao);
    glVertexAttribIFormat(index, n, type, offset);
}
void glVertexArrayAttribBinding(GLuint vao, GLuint index, GLuint slot) {
    VertexArray scope(vao);
    glVertexAttribBinding(index, slot);
}

void glBindTextureUnit(GLuint unit, GLuint texture) {
    const GLenum active = binding(GL_ACTIVE_TEXTURE);
    if (active != GL_TEXTURE0 + unit) glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texture);
    if (active != GL_TEXTURE0 + unit) glActiveTexture(active);
}
void glTextureStorage2D(GLuint texture, GLsizei levels, GLenum format, GLsizei w, GLsizei h) {
    tls_trace::TextureTimer timer(tls_trace::textures.storage_ns);
    Texture scope(texture);
    glTexStorage2D(GL_TEXTURE_2D, levels, format, w, h);
    ++tls_trace::textures.allocations;
}
#ifdef TLS_PORTABLE
namespace {
// Keep a page open for smaller mip levels. Only fence when leaving a page.
// The first write to any previously submitted page requires a signalled
// fence. A busy page always takes the ordinary client-memory path instead.
struct UnpackRing {
    static constexpr size_t page_size = 4u << 20, count = 8;
    GLuint buffer = 0;
    unsigned char* mapped = nullptr;
    EGLContext owner = EGL_NO_CONTEXT;
    GLsync fences[count]{};
    size_t page = 0, used = 0;
    bool enabled = false;

    bool submit(GLint level, GLint x, GLint y, GLsizei w, GLsizei h, const void* pixels) {
        if (!enabled || !pixels || w <= 0 || h <= 0 || !stream_requested.load(std::memory_order_relaxed))
            return false;
        const uint64_t bytes = uint64_t(w) * h * 4;
        if (bytes < 128 * 1024 || bytes > page_size || owner != eglGetCurrentContext()) return false;
        // With an external unpack buffer the caller's pointer is an offset.
        // Only copy tightly packed RGBA rows owned by the caller.
        if (binding(GL_PIXEL_UNPACK_BUFFER_BINDING) || binding(GL_UNPACK_ROW_LENGTH) ||
            binding(GL_UNPACK_SKIP_ROWS) || binding(GL_UNPACK_SKIP_PIXELS) ||
            binding(GL_UNPACK_ALIGNMENT) > 4) return false;
        if (bytes > page_size - used) {
            if (!fences[page]) {
                fences[page] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
                if (!fences[page]) { enabled = false; return false; }
                used = page_size;
            }
            const size_t next = (page + 1) % count;
            if (GLsync fence = fences[next]) {
                const GLenum ready = glClientWaitSync(fence, 0, 0);
                if (ready == GL_TIMEOUT_EXPIRED) { ++stream_stats.unpack_busy; return false; }
                if (ready != GL_ALREADY_SIGNALED && ready != GL_CONDITION_SATISFIED) {
                    enabled = false;
                    return false;
                }
                glDeleteSync(fence);
                fences[next] = nullptr;
            }
            page = next;
            used = 0;
        }
        const size_t offset = page * page_size + used;
        std::memcpy(mapped + offset, pixels, size_t(bytes));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
        glTexSubImage2D(GL_TEXTURE_2D, level, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE,
                        reinterpret_cast<const void*>(offset));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        used += size_t(bytes);
        tls_trace::textures.streamed = true;
        ++stream_stats.unpack_calls;
        stream_stats.unpack_bytes += bytes;
        return true;
    }
};
thread_local UnpackRing unpack;

// Check the actual mapped pixel-unpack path, including nonzero offsets.
// Only the startup probe reads pixels or waits for the GPU.
bool probe_unpack() {
    GLuint texture = 0, framebuffer = 0;
    glGenTextures(1, &texture);
    glGenFramebuffers(1, &framebuffer);
    bool ok = false;
    if (texture && framebuffer) {
        Texture bind(texture);
        Framebuffer read(GL_READ_FRAMEBUFFER, framebuffer);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 2, 1);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
            ok = true;
            for (uint32_t value : {0xff112233u, 0x66554422u}) {
                uint32_t src[2] = {value, ~value}, dst[2]{};
                std::memcpy(unpack.mapped + 64, src, sizeof src);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                                reinterpret_cast<const void*>(64));
                glReadPixels(0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, dst);
                if (std::memcmp(src, dst, sizeof src)) { ok = false; break; }
            }
        }
    }
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
    return ok;
}
} // namespace

void tls_gles_unpack_stop() {
    if (unpack.buffer && unpack.owner == eglGetCurrentContext()) {
        for (auto fence : unpack.fences) if (fence) glDeleteSync(fence);
        // Deletion implicitly unmaps. Queued GL commands retain the buffer.
        glDeleteBuffers(1, &unpack.buffer);
    }
    unpack = {};
}

bool tls_gles_unpack_start() {
    tls_gles_unpack_stop();
    if (!stream_requested.load(std::memory_order_relaxed) || std::getenv("TLS_021_UPLOADS"))
        return false;
    const auto storage_proc = checked_proc();
    if (!storage_proc || binding(GL_PIXEL_PACK_BUFFER_BINDING) || binding(GL_PACK_ROW_LENGTH) ||
        binding(GL_PACK_SKIP_ROWS) || binding(GL_PACK_SKIP_PIXELS) || binding(GL_UNPACK_ROW_LENGTH) ||
        binding(GL_UNPACK_SKIP_ROWS) || binding(GL_UNPACK_SKIP_PIXELS)) return false;
    unpack.owner = eglGetCurrentContext();
    glGenBuffers(1, &unpack.buffer);
    if (unpack.buffer) {
        const GLuint saved = binding(GL_PIXEL_UNPACK_BUFFER_BINDING);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack.buffer);
        constexpr GLsizeiptr size = UnpackRing::count * UnpackRing::page_size;
        storage_proc(GL_PIXEL_UNPACK_BUFFER, size, nullptr, write_map);
        if (glGetError() == GL_NO_ERROR)
            unpack.mapped = static_cast<unsigned char*>(glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, size, write_map));
        unpack.enabled = unpack.mapped && probe_unpack();
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, saved);
    }
    if (glGetError() != GL_NO_ERROR || !unpack.enabled) {
        tls_gles_unpack_stop();
        std::fprintf(stderr, "ES unpack: probe failed, using client memory\n");
        return false;
    }
    std::fprintf(stderr, "ES unpack: coherent, 8 x 4 MiB, uploads >= 128 KiB\n");
    return true;
}
#endif

void glTextureSubImage2D(GLuint texture, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                         GLenum format, GLenum type, const void* pixels) {
    tls_trace::TextureTimer timer(tls_trace::textures.upload_ns);
    Texture scope(texture);
#ifdef TLS_PORTABLE
    if (format != GL_RGBA || type != GL_UNSIGNED_BYTE || !unpack.submit(level, x, y, w, h, pixels))
#endif
        glTexSubImage2D(GL_TEXTURE_2D, level, x, y, w, h, format, type, pixels);
    if (w > 0 && h > 0 && format == GL_RGBA && type == GL_UNSIGNED_BYTE)
        tls_trace::textures.uploaded += uint64_t(w) * h * 4;
}
void glCompressedTextureSubImage2D(GLuint texture, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                                   GLenum format, GLsizei size, const void* data) {
    tls_trace::TextureTimer timer(tls_trace::textures.upload_ns);
    Texture scope(texture);
    glCompressedTexSubImage2D(GL_TEXTURE_2D, level, x, y, w, h, format, size, data);
    if (size > 0) tls_trace::textures.uploaded += size;
}
void glTextureParameteri(GLuint texture, GLenum name, GLint value) {
    Texture scope(texture);
    glTexParameteri(GL_TEXTURE_2D, name, value);
}
void glGenerateTextureMipmap(GLuint texture) {
    Texture scope(texture);
    glGenerateMipmap(GL_TEXTURE_2D);
}
void glGetTextureImage(GLuint texture, GLint level, GLenum format, GLenum type, GLsizei size, void* pixels) {
    // video.cpp reads RGBA8 textures, sometimes directly into a PBO.
    // Preserve the pixel pack state and pass offsets through untouched.
    Texture scope(texture);
    GLint w = 0, h = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_HEIGHT, &h);
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    Framebuffer read(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, level);
    glReadnPixels(0, 0, w, h, format, type, size, pixels);
    glDeleteFramebuffers(1, &fbo);
}

void glNamedFramebufferTexture(GLuint fbo, GLenum attachment, GLuint texture, GLint level) {
    Framebuffer draw(GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment, GL_TEXTURE_2D, texture, level);
}
GLenum glCheckNamedFramebufferStatus(GLuint fbo, GLenum target) {
    Framebuffer scope(target == GL_READ_FRAMEBUFFER ? GL_READ_FRAMEBUFFER : GL_DRAW_FRAMEBUFFER, fbo);
    return glCheckFramebufferStatus(target);
}
void glBlitNamedFramebuffer(GLuint src, GLuint dst, GLint sx0, GLint sy0, GLint sx1, GLint sy1,
                            GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter) {
    Framebuffer read(GL_READ_FRAMEBUFFER, src), draw(GL_DRAW_FRAMEBUFFER, dst);
    glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
}

void tls_gles_stream(bool enable) { stream_requested.store(enable, std::memory_order_relaxed); }

void glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void* data, GLbitfield flags) {
    rings.erase(buffer);
    Buffer scope(GL_COPY_WRITE_BUFFER, buffer);
    if (flags == write_map) {
        Ring& ring = rings[buffer];
        ring.capacity = size;
        ring.can_restore = data == nullptr;
        ring.mapped_fallback = stream_requested.load(std::memory_order_relaxed);
        if (ring.mapped_fallback) {
            if (auto proc = checked_proc()) {
                // Some drivers accept EXT storage and its mapping but reject
                // the optional immutable-storage query with GL_INVALID_ENUM.
                // Test the allocation itself. Never replace successful immutable
                // storage with glBufferData. The subsequent real map is decisive.
                for (int i = 0; i < 8; ++i) {
                    const auto prior = glGetError();
                    if (prior == GL_NO_ERROR) break;
                    std::fprintf(stderr, "ES rings: prior GL error %x before allocation\n", prior);
                }
                proc(GL_COPY_WRITE_BUFFER, size, data, storage);
                const GLenum error = glGetError();
                if (error == GL_NO_ERROR) {
                    ring.immutable = true;
                    return;
                }
                std::fprintf(stderr, "ES rings: allocation rejected (%x) for %lld bytes, trying mapped fallback\n",
                             error, (long long)size);
            }
        }
    }
    GLenum usage = flags & GL_MAP_PERSISTENT_BIT ? GL_STREAM_DRAW : data ? GL_STATIC_DRAW : GL_STREAM_READ;
    glBufferData(GL_COPY_WRITE_BUFFER, size, data, usage);
}
void* glMapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr size, GLbitfield flags) {
    if (flags & GL_MAP_PERSISTENT_BIT) {
        if (offset < 0 || size <= 0 || flags != write_map) return nullptr;
        auto it = rings.find(buffer);
        if (it == rings.end()) return nullptr;
        Ring& ring = it->second;
        if (offset > ring.capacity - size || ring.size) return nullptr;
        ring.offset = offset;
        ring.size = size;
        if (ring.immutable) {
            Buffer scope(GL_COPY_WRITE_BUFFER, buffer);
            if (void* ptr = glMapBufferRange(GL_COPY_WRITE_BUFFER, offset, size, write_map)) {
                std::fprintf(stderr, "ES rings: coherent mapping %lld bytes\n", (long long)size);
                return ptr;
            }
            // A short WRITE-only map can still work when a persistent map
            // fails. DYNAMIC_STORAGE_BIT_EXT also permits the final subdata path.
            std::fprintf(stderr, "ES rings: map rejected (%x) for %lld bytes, trying mapped fallback\n",
                         glGetError(), (long long)size);
        }
        ring.can_restore &= offset == 0 && size == ring.capacity;
        ring.bytes.reset(new (std::nothrow) unsigned char[size]());
        return ring.bytes.get();
    }
    Buffer scope(GL_COPY_READ_BUFFER, buffer);
    return glMapBufferRange(GL_COPY_READ_BUFFER, offset, size, flags);
}

namespace {
void upload_range(GLuint buffer, GLintptr offset, GLsizeiptr size, bool fenced) {
    auto it = rings.find(buffer);
    if (it == rings.end() || size <= 0) return;
    Ring& ring = it->second;
    if (offset < ring.offset || offset - ring.offset > ring.size - size) return;
    stream_stats.bytes += size;
    if (!ring.bytes) {
        ++stream_stats.direct;
        return; // written directly into a coherent mapping by video.cpp
    }
    const auto begin = StreamClock::now();
    {
        Buffer scope(GL_COPY_WRITE_BUFFER, buffer);
        const auto* src = ring.bytes.get() + (offset - ring.offset);
        bool uploaded = false;
        if (fenced && ring.mapped_fallback) {
            // Only invalidate the caller's fence-protected span. Other parts
            // of the same buffer can still be referenced by queued draws or
            // by retained meshes. Unmap before submitting the consuming draw.
            constexpr GLbitfield access = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT |
                                          GL_MAP_UNSYNCHRONIZED_BIT;
            if (void* dst = glMapBufferRange(GL_COPY_WRITE_BUFFER, offset, size, access)) {
                std::memcpy(dst, src, size);
                if (glUnmapBuffer(GL_COPY_WRITE_BUFFER) != GL_TRUE) {
                    // A failed unmap invalidates the whole store. The runtime's
                    // CPU mirror covers the complete buffer, including meshes.
                    if (!ring.can_restore)
                        throw std::runtime_error("ES range map lost a partially shadowed buffer");
                    ring.mapped_fallback = false;
                    glBufferSubData(GL_COPY_WRITE_BUFFER, 0, ring.capacity, ring.bytes.get());
                    if (glGetError() != GL_NO_ERROR)
                        throw std::runtime_error("Cannot restore ES buffer after unmap failure");
                    ++stream_stats.staged;
                    std::fprintf(stderr, "ES rings: lost mapping, restored full buffer, using staging\n");
                } else {
                    ++stream_stats.mapped;
                    if (!ring.mapped_logged) {
                        std::fprintf(stderr, "ES rings: mapped fallback for %lld bytes\n", (long long)ring.size);
                        ring.mapped_logged = true;
                    }
                }
                uploaded = true;
            } else {
                ring.mapped_fallback = false;
                std::fprintf(stderr, "ES rings: range map rejected (%x), using staging\n", glGetError());
            }
        }
        if (!uploaded) {
            glBufferSubData(GL_COPY_WRITE_BUFFER, offset, size, src);
            ++stream_stats.staged;
        }
    }
    stream_stats.upload_ns += elapsed_ns(begin);
}
} // namespace

void tls_gles_upload(GLuint buffer, GLintptr offset, GLsizeiptr size) {
    upload_range(buffer, offset, size, false);
}
void tls_gles_upload_fenced(GLuint buffer, GLintptr offset, GLsizeiptr size) {
    upload_range(buffer, offset, size, true);
}
void tls_gles_bind_uniform(GLuint binding, GLuint buffer, GLintptr offset, GLsizeiptr size) {
    const auto start = StreamClock::now();
    glBindBufferRange(GL_UNIFORM_BUFFER, binding, buffer, offset, size);
    stream_stats.bind_ns += elapsed_ns(start);
    ++stream_stats.binds;
}
TlsStreamStats tls_gles_take_stream_stats() {
    const auto last = stream_stats;
    stream_stats = {};
    return last;
}
GLboolean glUnmapNamedBuffer(GLuint buffer) {
    Buffer scope(GL_COPY_READ_BUFFER, buffer);
    if (auto it = rings.find(buffer); it != rings.end()) {
        if (it->second.immutable && !it->second.bytes) {
            rings.erase(it);
            return glUnmapBuffer(GL_COPY_READ_BUFFER);
        }
        // A temporary read of the GPU buffer (e.g. the diagnostic's UBO
        // check) must leave its separately allocated CPU write ring alive.
        GLint mapped = GL_FALSE;
        glGetBufferParameteriv(GL_COPY_READ_BUFFER, GL_BUFFER_MAPPED, &mapped);
        if (!mapped) {
            rings.erase(it);
            return GL_TRUE;
        }
    }
    return glUnmapBuffer(GL_COPY_READ_BUFFER);
}
void glGetNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, void* data) {
    if (auto it = rings.find(buffer); it != rings.end() && it->second.immutable) {
        read_coherent(buffer, offset, size, data);
        return;
    }
    if (const void* pixels = glMapNamedBufferRange(buffer, offset, size, GL_MAP_READ_BIT)) {
        std::memcpy(data, pixels, size);
        glUnmapNamedBuffer(buffer);
    }
}

bool tls_gles_read_depth(GLuint depth, GLsizei width, GLsizei height, float* pixels) {
    if (width <= 0 || height <= 0 || !pixels) return false;
    // Copy only the active part of the EFB texture. Its allocated size can
    // be larger when the scale changes. texelFetch keeps depth precision.
    static constexpr const char* source = R"(#version 320 es
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform highp sampler2D src;
layout(location = 0) uniform highp ivec2 extent;
layout(std430, binding = 0) writeonly buffer Depth { highp float z[]; };
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (all(lessThan(p, extent))) z[p.y * extent.x + p.x] = texelFetch(src, p, 0).r;
}
)";
    static thread_local GLuint program = 0;
    if (!program) {
        program = glCreateShaderProgramv(GL_COMPUTE_SHADER, 1, &source);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            glDeleteProgram(program);
            program = 0;
            return false;
        }
    }

    // This runs in the middle of a draw stream. Restore every changed
    // binding, including the indexed and generic SSBO targets separately.
    const GLuint current = binding(GL_CURRENT_PROGRAM);
    const GLenum active = binding(GL_ACTIVE_TEXTURE);
    glActiveTexture(GL_TEXTURE0);
    const GLuint sampler = binding(GL_SAMPLER_BINDING);
    const GLuint texture = binding(GL_TEXTURE_BINDING_2D);
    const GLuint ssbo = binding(GL_SHADER_STORAGE_BUFFER_BINDING);
    GLint slot = 0;
    GLint64 start = 0, length = 0;
    glGetIntegeri_v(GL_SHADER_STORAGE_BUFFER_BINDING, 0, &slot);
    glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_START, 0, &start);
    glGetInteger64i_v(GL_SHADER_STORAGE_BUFFER_SIZE, 0, &length);

    const GLsizeiptr size = static_cast<GLsizeiptr>(width) * height * sizeof(float);
    GLuint buffer;
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buffer);
    glBufferData(GL_SHADER_STORAGE_BUFFER, size, nullptr, GL_STREAM_READ);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buffer);
    glBindTexture(GL_TEXTURE_2D, depth);
    glBindSampler(0, 0);
    glUseProgram(program);
    glUniform2i(0, width, height);
    glDispatchCompute((width + 7) / 8, (height + 7) / 8, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    bool ok = false;
    if (const void* ptr = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, size, GL_MAP_READ_BIT)) {
        std::memcpy(pixels, ptr, size);
        ok = glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    }

    glUseProgram(current);
    glBindSampler(0, sampler);
    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(active);
    if (slot && length) glBindBufferRange(GL_SHADER_STORAGE_BUFFER, 0, slot, start, length);
    else glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, slot);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, ssbo);
    glDeleteBuffers(1, &buffer);
    return ok;
}

// Host regression test for an ES driver accepting a coherent test buffer,
// then returning 0x500 on the immutable-storage query or real allocations.
// Only the calls below are intercepted. Mesa executes uploads and GPU copies.
#include "gles.h"
#include "texture_stats.h"
#include <EGL/egl.h>
#include <GLES2/gl2ext.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <stdexcept>
#include <string_view>

#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

namespace {
std::string_view scenario;
PFNGLBUFFERSTORAGEEXTPROC real_storage;
constexpr GLsizeiptr allocation = 4096;
constexpr GLbitfield persistent = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
constexpr GLbitfield fenced = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT;
int probes, queries, rejected, mapped, attempted, subdata;
bool corrupt_next;
int polls = 0;
bool coherent() { return scenario == "query" || scenario == "large"; }
}

extern "C" {
decltype(eglGetProcAddress) __real_eglGetProcAddress;
decltype(glGetBufferParameteriv) __real_glGetBufferParameteriv;
decltype(glMapBufferRange) __real_glMapBufferRange;
decltype(glUnmapBuffer) __real_glUnmapBuffer;
decltype(glClientWaitSync) __real_glClientWaitSync;
decltype(glTexSubImage2D) __real_glTexSubImage2D;

GLenum __wrap_glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) {
    REQUIRE(flags == 0 && timeout == 0);
    if (++polls == 1) return GL_TIMEOUT_EXPIRED;
    return __real_glClientWaitSync(sync, flags, timeout);
}

void __wrap_glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                           GLenum format, GLenum type, const void* data) {
    if (scenario == "probe" && w == 2 && h == 1) return; // simulate a broken driver
    __real_glTexSubImage2D(target, level, x, y, w, h, format, type, data);
}
decltype(glBufferSubData) __real_glBufferSubData;

// Deliberately submit an unknown parameter to a bound buffer. The error
// belongs to the actual EGL context and must be handled by the adapter.
static void invalid_enum() {
    GLint tmp = 0;
    __real_glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_NONE, &tmp);
}

void __wrap_glGetBufferParameteriv(GLenum target, GLenum pname, GLint* out) {
    if (coherent() && pname == GL_BUFFER_IMMUTABLE_STORAGE_EXT) {
        ++queries;
        invalid_enum();
        return;
    }
    __real_glGetBufferParameteriv(target, pname, out);
}

static void storage(GLenum target, GLsizeiptr len, const void* data, GLbitfield flags) {
    if (len < allocation) ++probes;
    else if (scenario == "storage" || scenario == "range" || scenario == "loss") {
        ++rejected;
        invalid_enum();
        return;
    }
    real_storage(target, len, data, flags);
}

auto __wrap_eglGetProcAddress(const char* name) -> decltype(eglGetProcAddress(name)) {
    auto result = __real_eglGetProcAddress(name);
    if (result && !std::strcmp(name, "glBufferStorageEXT")) {
        if (scenario == "missing") return nullptr;
        real_storage = reinterpret_cast<PFNGLBUFFERSTORAGEEXTPROC>(result);
        return reinterpret_cast<decltype(result)>(storage);
    }
    return result;
}

void* __wrap_glMapBufferRange(GLenum target, GLintptr at, GLsizeiptr len, GLbitfield flags) {
    if (scenario == "persistent" && (flags & GL_MAP_PERSISTENT_BIT) && len >= allocation) {
        ++rejected;
        invalid_enum();
        return nullptr;
    }
    if (flags & GL_MAP_UNSYNCHRONIZED_BIT) {
        REQUIRE(flags == fenced);
        REQUIRE(target == GL_COPY_WRITE_BUFFER && (at == 256 || at == 1024) && len == 256);
        if (++attempted == 1 && scenario == "range") {
            invalid_enum();
            return nullptr;
        }
        if (scenario == "loss" && attempted == 2) corrupt_next = true;
        else ++mapped;
    }
    return __real_glMapBufferRange(target, at, len, flags);
}

GLboolean __wrap_glUnmapBuffer(GLenum target) {
    const GLboolean ok = __real_glUnmapBuffer(target);
    if (!corrupt_next) return ok;
    corrupt_next = false;
    REQUIRE(ok && target == GL_COPY_WRITE_BUFFER);
    // GL_FALSE invalidates the *entire* store. Erase the earlier dynamic
    // and retained bytes too, so retrying just the newest write fails.
    static const unsigned char zero[allocation]{};
    __real_glBufferSubData(target, 0, allocation, zero);
    return GL_FALSE;
}

void __wrap_glBufferSubData(GLenum target, GLintptr at, GLsizeiptr len, const void* data) {
    if (target == GL_COPY_WRITE_BUFFER) ++subdata;
    __real_glBufferSubData(target, at, len, data);
}
}

static void check_unpack() {
    GLuint textures[2], fbo, other;
    glGenTextures(2, textures);
    glGenFramebuffers(1, &fbo);
    glGenBuffers(1, &other);
    glBindTexture(GL_TEXTURE_2D, textures[0]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, other);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    auto check_binding = [](GLenum name, GLuint expected) {
        GLint value = -1;
        glGetIntegerv(name, &value);
        REQUIRE(GLuint(value) == expected);
    };
    tls_gles_stream(false);
    REQUIRE(!tls_gles_unpack_start());
    tls_gles_stream(true);
    setenv("TLS_021_UPLOADS", "1", 1);
    REQUIRE(!tls_gles_unpack_start());
    unsetenv("TLS_021_UPLOADS");
    const bool direct = scenario == "unpack";
    REQUIRE(tls_gles_unpack_start() == direct);
    check_binding(GL_PIXEL_UNPACK_BUFFER_BINDING, other);
    check_binding(GL_TEXTURE_BINDING_2D, textures[0]);
    check_binding(GL_READ_FRAMEBUFFER_BINDING, fbo);
    REQUIRE(glGetError() == GL_NO_ERROR);
    glTextureStorage2D(textures[1], 1, GL_RGBA8, 1024, 1024);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[1], 0);
    REQUIRE(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    std::vector<uint32_t> pixels(1024 * 1024 + 1024), got(1024 * 1024);
    auto send = [&](int height, uint32_t seed, bool external = false, bool skip = false) {
        const int count = height * 1024;
        for (int i = 0; i < count + 1024; ++i) pixels[i] = seed ^ (uint32_t(i) * 0x23571113u);
        if (external) glBufferData(GL_PIXEL_UNPACK_BUFFER, pixels.size() * 4, pixels.data(), GL_STREAM_DRAW);
        if (skip) glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
        glTextureSubImage2D(textures[1], 0, 0, 0, 1024, height, GL_RGBA, GL_UNSIGNED_BYTE,
                            external ? reinterpret_cast<const void*>(4096) : pixels.data());
        if (skip) glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        check_binding(GL_PIXEL_UNPACK_BUFFER_BINDING, external ? other : 0);
        check_binding(GL_TEXTURE_BINDING_2D, textures[0]);
        glReadPixels(0, 0, 1024, height, GL_RGBA, GL_UNSIGNED_BYTE, got.data());
        REQUIRE(glGetError() == GL_NO_ERROR);
        REQUIRE(!std::memcmp(got.data(), pixels.data() + (skip || external ? 1024 : 0), count * 4));
    };
    send(32, 5, true);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    send(32, 6, false, true);
    send(31, 7);
    tls_gles_stream(false);
    send(32, 8);
    tls_gles_stream(true);
    REQUIRE(!tls_gles_take_stream_stats().unpack_calls);
    REQUIRE(!tls_trace::textures.streamed);
    send(32, 9);
    send(992, 10); // complete the first page using two uploads
    for (int i = 0; i < 7; ++i) send(1024, 11 + i);
    REQUIRE(tls_trace::textures.streamed == direct);
    tls_trace::textures.take();
    send(1024, 18); // queue saturated, injected timeout
    REQUIRE(!tls_trace::textures.streamed);
    send(1024, 19); // page now available again
    const auto stats = tls_gles_take_stream_stats();
    REQUIRE(stats.unpack_busy == (direct ? 1u : 0u));
    REQUIRE(stats.unpack_calls == (direct ? 10u : 0u));
    REQUIRE(stats.unpack_bytes == (direct ? 36u << 20 : 0u));
    REQUIRE(polls == (direct ? 2 : 0));
    tls_gles_unpack_stop();
    tls_gles_unpack_stop();
    send(32, 20);
    REQUIRE(!tls_gles_take_stream_stats().unpack_calls);
    if (direct) {
        // Match the 25,586 KiB peak from the 0.21 trace with synthetic
        // textures. Queue the entire burst before any readback. Reusing
        // the CPU source and dropping the ring must preserve every image.
        REQUIRE(tls_gles_unpack_start());
        GLuint images[7];
        glGenTextures(7, images);
        for (int i = 0; i < 7; ++i) {
            const int w = i < 6 ? 1024 : 512, h = i < 6 ? 1024 : 505;
            glTextureStorage2D(images[i], 1, GL_RGBA8, w, h);
            for (int j = 0; j < w * h; ++j) pixels[j] = uint32_t(j) ^ (0x11223344u * (i + 1));
            glTextureSubImage2D(images[i], 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        }
        tls_gles_unpack_stop();
        const auto burst = tls_gles_take_stream_stats();
        REQUIRE(burst.unpack_calls == 7 && burst.unpack_bytes == 25586 * 1024);
        for (int i = 0; i < 7; ++i) {
            const int w = i < 6 ? 1024 : 512, h = i < 6 ? 1024 : 505;
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, images[i], 0);
            glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, got.data());
            REQUIRE(glGetError() == GL_NO_ERROR);
            for (int j = 0; j < w * h; ++j) REQUIRE(got[j] == (uint32_t(j) ^ (0x11223344u * (i + 1))));
        }
        glDeleteTextures(7, images);
        std::puts("PASS   25,586 KiB queued synthetic transition, verified after unpack teardown");
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(2, textures);
    glDeleteBuffers(1, &other);
    std::printf("PASS   %.*s pixel-unpack probe, exact RGBA, bindings, page reuse and fallback\n",
                int(scenario.size()), scenario.data());
}

static void check() {
    GLuint buf[5];
    glGenBuffers(5, buf);
    glBindBuffer(GL_COPY_READ_BUFFER, buf[3]);
    glBindBuffer(GL_COPY_WRITE_BUFFER, buf[4]);
    glBufferData(GL_COPY_WRITE_BUFFER, allocation, nullptr, GL_STREAM_READ);
    if (coherent()) {
        GLint value = -1;
        glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, GL_BUFFER_IMMUTABLE_STORAGE_EXT, &value);
        REQUIRE(value == -1 && glGetError() == GL_INVALID_ENUM);
        queries = 0;
    }
    tls_gles_stream(scenario != "disabled");
    // video.cpp keeps all three rings live together. The vertex stride is
    // 132 bytes. Its 64 MiB stream is followed by 32 MiB of kept geometry.
    constexpr GLsizeiptr mb = 1 << 20;
    constexpr GLsizeiptr large[] = {(64*mb/132 + 1 + 32*mb/132)*132, 8*mb + 0x10000/4*6*4, 32*mb};
    for (unsigned i = 0; i < 3; ++i) {
        const GLsizeiptr size = scenario == "large" ? large[i] : allocation;
        const std::array<GLintptr, 3> offsets{256, size - 256, size / 4};
        glNamedBufferStorage(buf[i], size, nullptr, persistent);
        REQUIRE(glGetError() == GL_NO_ERROR);
        auto* bytes = static_cast<unsigned char*>(glMapNamedBufferRange(buf[i], 0, size, persistent));
        REQUIRE(bytes && glGetError() == GL_NO_ERROR);
        // Retained mesh storage must never use unsynchronised writes. The
        // other offsets simulate two independently fenced dynamic ranges.
        for (int j = 0; j < 3; ++j) {
            const auto at = offsets[j];
            std::memset(bytes + at, int(3*i + j + 1), 256);
            if (j == 1) tls_gles_upload(buf[i], at, 256);
            else tls_gles_upload_fenced(buf[i], at, 256);
        }
        if (scenario == "loss" && i == 0) {
            // This ring has just lost its mapping. Its next write must use
            // subdata, but the other two rings should keep their fast paths.
            std::memset(bytes + 1536, 41, 256);
            tls_gles_upload_fenced(buf[i], 1536, 256);
        }
        if (i == 2) tls_gles_bind_uniform(0, buf[i], 0, 256);
        GLint read = 0, write = 0;
        glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &read);
        glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &write);
        REQUIRE(read == GLint(buf[3]) && write == GLint(buf[4]));
        glBindBuffer(GL_COPY_READ_BUFFER, buf[i]);
        GLint live = -1;
        glGetBufferParameteriv(GL_COPY_READ_BUFFER, GL_BUFFER_MAPPED, &live);
        REQUIRE(live == (coherent() ? GL_TRUE : GL_FALSE));
        // Read a *different* object's storage after the GPU copy. This
        // catches implementations that updated only their CPU shadow.
        for (int j = 0; j < 3; ++j)
            glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, offsets[j], 256*j, 256);
        auto* copy = static_cast<unsigned char*>(glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, 768, GL_MAP_READ_BIT));
        REQUIRE(copy && glGetError() == GL_NO_ERROR);
        for (int j = 0; j < 768; ++j) REQUIRE(copy[j] == 3*i + j/256 + 1);
        REQUIRE(glUnmapBuffer(GL_COPY_WRITE_BUFFER));
        glBindBuffer(GL_COPY_READ_BUFFER, buf[3]);
    }
    for (unsigned i = 0; i < 3; ++i) {
        REQUIRE(glUnmapNamedBuffer(buf[i]));
        REQUIRE(glGetError() == GL_NO_ERROR);
    }
    glDeleteBuffers(5, buf);
    std::printf("%.*s: probe %d, rejected %d, fenced maps %d/%d, subdata %d\n",
                int(scenario.size()), scenario.data(), probes, rejected, mapped, attempted, subdata);
    REQUIRE(queries == 0);
    REQUIRE(probes == ((scenario == "disabled" || scenario == "missing") ? 0 : 1));
    const auto stats = tls_gles_take_stream_stats();
    REQUIRE(stats.bytes >= 9*256 && stats.binds == 1);
    REQUIRE(stats.direct == (coherent() ? 9u : 0u));
    REQUIRE(stats.mapped == uint64_t(mapped) && stats.staged == uint64_t(subdata));
    REQUIRE(tls_gles_take_stream_stats().bytes == 0);
    if (coherent()) REQUIRE(attempted == 0 && subdata == 0);
    if (scenario == "storage") REQUIRE(rejected > 0);
    if (scenario == "storage" || scenario == "missing") REQUIRE(mapped == 6 && subdata == 3);
    if (scenario == "range") REQUIRE(rejected > 0 && attempted == 5 && mapped == 4 && subdata == 5);
    if (scenario == "loss") REQUIRE(rejected > 0 && attempted == 6 && mapped == 5 && subdata == 5);
    if (scenario == "persistent") REQUIRE(rejected > 0 && mapped == 6 && subdata == 3);
    if (scenario == "disabled") REQUIRE(attempted == 0 && subdata == 9);
}

int main(int argc, char** argv) try {
    REQUIRE(argc == 2);
    scenario = argv[1];
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    REQUIRE(eglInitialize(d, nullptr, nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    EGLConfig cfg;
    EGLint n;
    REQUIRE(eglChooseConfig(d, attrs, &cfg, 1, &n) && n);
    EGLContext context = eglCreateContext(d, cfg, EGL_NO_CONTEXT, version);
    REQUIRE(context && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, context));
    if (scenario == "unpack" || scenario == "probe" || scenario == "missing" ||
        scenario == "storage" || scenario == "persistent") check_unpack();
    if (scenario != "unpack" && scenario != "probe") {
        rejected = 0;
        check();
    }
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, context);
    eglTerminate(d);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "%s failed at %s\n", argv[1], e.what());
    return 1;
}

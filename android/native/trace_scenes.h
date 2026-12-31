#pragma once
#include <GLES3/gl32.h>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// Optional visual reference for the timing trace. The presentation worker
// owns this object and calls open/close with its GLES context current.
// Read only from the game FBO. Android UI and other windows are excluded.
class TlsTraceScenes {
    using Clock = std::chrono::steady_clock;
    static constexpr unsigned capacity = 200, buffers = 3;
    static constexpr auto spacing = std::chrono::milliseconds(300);
    static constexpr unsigned tail = 30;

    // Little endian on Android ARM64 and the Linux harness. The game's
    // source row zero appears at the top of the window (see blit).
    struct Header {
        char magic[8];
        uint32_t version, w, h, channels, slots, stride;
        uint64_t session;
        // Previously reserved. Both readers skip these bytes. Remember the
        // first mark even if a surface change interrupts the last half second.
        uint64_t clip_end_ns;
        uint32_t clip_left;
        uint8_t reserved[12];
    };
    struct Record {
        uint64_t sequence, picture, time_ns;
        uint32_t flags, reserved;
    };
    static_assert(sizeof(Header) == 64 && sizeof(Record) == 32);
    // Only the explicit one-run glitch recorder needs enough detail to
    // resolve thin moving edges. Sparse thumbnails retain their old cost.
    unsigned width{}, height{}, bytes{}, stride{}, size{};

    uint8_t* data = nullptr;
    uint64_t sequence = 0;
    GLuint fbo = 0, color = 0, pbos[buffers]{};
    GLsync pending[buffers]{};
    Record meta[buffers]{};
    unsigned first = 0, count = 0;
    Clock::time_point next{}, burst_until{};
    uint32_t burst_left = 0;
    bool rolling = false;

    uint8_t* slot(unsigned index) const { return data + sizeof(Header) + index * stride; }

    bool map_file(const char* directory, uint64_t session) {
        const int dir = ::open(directory, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (dir < 0) return false;
        const int fd = openat(dir, "scenes.bin", O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
        ::close(dir);
        if (fd < 0) return false;
        const Header header{{'T','L','S','S','C','0','1','5'}, 1, width, height, 4, capacity, stride, session, 0, 0, {}};
        struct stat st{};
        Header prior{};
        void* mapping = MAP_FAILED;
        if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1) {
            const bool keep = st.st_size == size && pread(fd, &prior, sizeof prior, 0) == sizeof prior
                              && !std::memcmp(&header, &prior, offsetof(Header, clip_end_ns));
            // Reserve space up front. A sparse mapping could fault on first
            // write during gameplay if the device runs out of space.
            if ((keep || !ftruncate(fd, 0)) && !posix_fallocate(fd, 0, size))
                mapping = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (mapping != MAP_FAILED && !keep) std::memcpy(mapping, &header, sizeof header);
            if (mapping != MAP_FAILED && keep && rolling && prior.clip_end_ns) {
                burst_until = Clock::time_point(std::chrono::nanoseconds(prior.clip_end_ns));
                burst_left = prior.clip_left <= tail ? prior.clip_left : 0;
            }
        }
        ::close(fd);
        if (mapping == MAP_FAILED) return false;
        data = static_cast<uint8_t*>(mapping);
        // A surface replacement reopens the same session.
        for (unsigned i = 0; i < capacity; ++i) {
            uint64_t seq;
            std::memcpy(&seq, slot(i), sizeof seq);
            if (seq > sequence && (seq - 1) % capacity == i) sequence = seq;
        }
        return true;
    }

    // Drain only the oldest completed sample. No map before its fence
    // signals and no explicit wait, even on shutdown.
    bool poll() {
        const auto status = glClientWaitSync(pending[first], 0, 0);
        if (status == GL_TIMEOUT_EXPIRED) return true;
        if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) return false;
        GLint pack;
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pbos[first]);
        void* pixels = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, bytes, GL_MAP_READ_BIT);
        bool valid = false;
        if (pixels) {
            uint8_t* out = slot(sequence % capacity);
            // Zero sequence makes a torn slot ignorable after process death.
            std::memcpy(out, &meta[first], sizeof(Record));
            std::memcpy(out + sizeof(Record), pixels, bytes);
            valid = glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            if (valid) {
                ++sequence;
                std::atomic_thread_fence(std::memory_order_release);
                std::memcpy(out, &sequence, sizeof sequence);
            }
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
        glDeleteSync(pending[first]);
        pending[first] = nullptr;
        first = (first + 1) % buffers;
        --count;
        return valid && glGetError() == GL_NO_ERROR;
    }

    bool submit(unsigned index, int w, int h) {
        GLint read, draw, pack, alignment, row, x, y;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        if (!read) return false; // Never read the window.
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
        glGetIntegerv(GL_PACK_SKIP_PIXELS, &x);
        glGetIntegerv(GL_PACK_SKIP_ROWS, &y);
        const bool scissor = glIsEnabled(GL_SCISSOR_TEST);
        if (scissor) glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glBlitFramebuffer(0, 0, w, h, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pbos[index]);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        if (glGetError() == GL_NO_ERROR) {
            glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            pending[index] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            // The presenter's normal texture release flush follows capture.
        }
        glPixelStorei(GL_PACK_ALIGNMENT, alignment);
        glPixelStorei(GL_PACK_ROW_LENGTH, row);
        glPixelStorei(GL_PACK_SKIP_PIXELS, x);
        glPixelStorei(GL_PACK_SKIP_ROWS, y);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        if (scissor) glEnable(GL_SCISSOR_TEST);
        return pending[index] && glGetError() == GL_NO_ERROR;
    }

public:
    TlsTraceScenes() = default;
    TlsTraceScenes(const TlsTraceScenes&) = delete;
    TlsTraceScenes& operator=(const TlsTraceScenes&) = delete;

    bool open(const char* directory, uint64_t session, bool rolling_clip = false) {
        close();
        rolling = rolling_clip;
        width = rolling ? 320 : 160;
        height = rolling ? 180 : 90;
        bytes = width * height * 4;
        stride = sizeof(Record) + bytes;
        size = sizeof(Header) + capacity * stride;
        if (!directory || !*directory || !map_file(directory, session)) return false;
        GLint draw, render, pack;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &render);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glGenRenderbuffers(1, &color);
        glBindRenderbuffer(GL_RENDERBUFFER, color);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
        const bool complete = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glGenBuffers(buffers, pbos);
        for (auto pbo : pbos) {
            glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
            glBufferData(GL_PIXEL_PACK_BUFFER, bytes, nullptr, GL_STREAM_READ);
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
        glBindRenderbuffer(GL_RENDERBUFFER, render);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        if (!complete || glGetError() != GL_NO_ERROR) close();
        return data != nullptr;
    }

    // Sparse mode allows repeated one-second bursts. In rolling mode only
    // the first mark sets a stop point, leaving room for 170 earlier samples.
    void burst(Clock::time_point start) {
        if (!data) return;
        if (rolling) {
            if (burst_until != Clock::time_point{}) return;
            burst_until = start + std::chrono::milliseconds(500);
            burst_left = tail;
            const uint64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(burst_until.time_since_epoch()).count();
            std::memcpy(data + offsetof(Header, clip_end_ns), &ns, sizeof ns);
            std::memcpy(data + offsetof(Header, clip_left), &burst_left, sizeof burst_left);
        } else {
            burst_until = start + std::chrono::seconds(1);
            burst_left = 60;
        }
    }

    bool capture(int w, int h, uint64_t id, Clock::time_point time, bool middle, bool wide) {
        if (!data) return false;
        const bool fast = burst_left && time < burst_until;
        const bool frozen = rolling && burst_until != Clock::time_point{} && !fast;
        // Once frozen, drain any completed reads and leave an unsignalled
        // fence for the next picture. Do no GL work after the last read.
        while (count) {
            const unsigned before = count;
            if (!poll()) {
                close();
                return false;
            }
            if (!frozen || count == before) break;
        }
        if (frozen || !id || w <= 0 || h <= 0 || (!rolling && !fast && time < next)) return false;
        next = time + spacing;
        if (count == buffers) return false;
        const unsigned index = (first + count) % buffers;
        if (!submit(index, w, h)) {
            close();
            return false;
        }
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch());
        if (fast) {
            --burst_left;
            if (rolling) std::memcpy(data + offsetof(Header, clip_left), &burst_left, sizeof burst_left);
        }
        const unsigned flags = unsigned(middle) | (unsigned(wide) << 1) | (unsigned(fast) << 2) | (unsigned(rolling) << 3);
        meta[index] = {0, id, static_cast<uint64_t>(ns.count()), flags, 0};
        ++count;
        return true;
    }

    void close() {
        if (!data) return;
        // Delete unsignalled buffers and let the driver retire them.
        for (auto& fence : pending) {
            if (fence) glDeleteSync(fence);
            fence = nullptr;
        }
        glDeleteBuffers(buffers, pbos);
        glDeleteFramebuffers(1, &fbo);
        glDeleteRenderbuffers(1, &color);
        // A failed optional read must not poison the next window blit.
        for (int i = 0; i < 8 && glGetError() != GL_NO_ERROR; ++i) {}
        munmap(data, size);
        data = nullptr;
        sequence = first = count = 0;
        next = burst_until = {};
        burst_left = 0;
        fbo = color = 0;
        for (auto& p : pbos) p = 0;
    }
};

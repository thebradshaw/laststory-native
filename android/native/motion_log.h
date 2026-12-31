#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// One producer on the renderer thread. Open before the renderer starts and
// close after it stops. Exporters read the file only after the session ends.
namespace tls_motion_log {
struct Sample {
    uint64_t frame, key;
    uint32_t draw, owner, view, tag, row, vertex, flags, count;
    float score, limit, width, height;
    float payload[112];
};
struct Header {
    char magic[8];
    uint32_t version, stride, slots, reserved;
    uint64_t session;
    uint32_t used, reserved2;
    uint64_t total_draws, total_flagged, total_repaired;
};
inline constexpr unsigned slots = 256;
struct File { Header header; Sample samples[slots]; };
inline constexpr size_t bytes = sizeof(File);
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(Header) == 64 && offsetof(Header, session) == 24 &&
              offsetof(Header, used) == 32 && offsetof(Header, total_draws) == 40);
static_assert(sizeof(Sample) == 512 && offsetof(Sample, flags) == 40 &&
              offsetof(Sample, score) == 48 && offsetof(Sample, payload) == 64);
static_assert(bytes == 64 + slots * 512);

namespace detail {
inline File* file{};
inline int fd = -1;

// Move only score/index pairs when ranking. Rejecting a lower score takes
// one comparison and the mapped samples never have to be sorted or copied.
template<unsigned N> struct Strongest {
    struct Entry { float score; unsigned slot; };
    Entry heap[N];
    unsigned count;
    static bool lower(Entry a, Entry b) { return a.score > b.score; }
    bool full() const { return count == N; }
    bool accepts(float score) const { return !full() || score > heap[0].score; }
    unsigned spare() const { return full() ? heap[0].slot : file->header.used; }
    void retain(float score, unsigned slot) {
        if (full()) {
            std::pop_heap(heap, heap + count, lower);
            --count;
        }
        heap[count++] = {score, slot};
        std::push_heap(heap, heap + count, lower);
    }
};

constexpr unsigned recent = 48, strongest = 128, misses = 48, controls = 32;
static_assert(recent + strongest + misses + controls == slots);
struct Selection {
    uint64_t next;
    unsigned latest[recent];
    Strongest<strongest> peaks;
    Strongest<misses> near;
    unsigned baseline[controls];
    uint64_t seen, random;
};
inline Selection state{};

inline void write(unsigned slot, const Sample& src) {
    auto& dest = file->samples[slot];
    // A process killed during replacement leaves a zero frame to skip.
    // Publish the row before growing the valid prefix of the file.
    __atomic_store_n(&dest.frame, uint64_t(0), __ATOMIC_RELAXED);
    std::atomic_thread_fence(std::memory_order_release);
    constexpr size_t offset = offsetof(Sample, key);
    std::memcpy(reinterpret_cast<unsigned char*>(&dest) + offset,
                reinterpret_cast<const unsigned char*>(&src) + offset, sizeof(Sample) - offset);
    __atomic_store_n(&dest.frame, src.frame, __ATOMIC_RELEASE);
    if (slot == file->header.used)
        __atomic_store_n(&file->header.used, slot + 1, __ATOMIC_RELEASE);
}

// Reservoir sample the ordinary draws across the whole run. If an existing
// near-miss is displaced, keep it in place and return a different free slot.
// A result of 'slots' means the incoming control was not selected.
inline unsigned control(unsigned displaced = slots) {
    auto& s = state;
    uint64_t index = s.seen++;
    if (index >= controls) {
        s.random ^= s.random << 13;
        s.random ^= s.random >> 7;
        s.random ^= s.random << 17;
        index = s.random % s.seen;
        if (index >= controls) return displaced;
    }
    const unsigned free = s.seen > controls ? s.baseline[index] : file->header.used;
    s.baseline[index] = displaced == slots ? free : displaced;
    return free;
}
} // namespace detail

inline bool active() noexcept { return detail::file != nullptr; }

inline void finish() noexcept {
    if (detail::file) ::munmap(detail::file, bytes);
    detail::file = nullptr;
    if (detail::fd >= 0) ::close(detail::fd);
    detail::fd = -1;
}

inline bool start(const std::string& directory, uint64_t session) noexcept {
    if (active()) return false;
    const int dir = ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dir < 0) return false;
    const int fd = ::openat(dir, "motion.bin", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    ::close(dir);
    if (fd < 0) return false;
    struct flock lock{};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    struct stat st{};
    // Reserve the file before touching any pages. A failed optional capture
    // must never turn into a delayed allocation failure on the renderer.
    if (::fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != ::geteuid() ||
        ::fcntl(fd, F_SETLK, &lock) || ::fchmod(fd, 0600) || ::ftruncate(fd, 0) ||
        ::posix_fallocate(fd, 0, bytes)) {
        ::close(fd);
        return false;
    }
    void* mem = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) {
        ::close(fd);
        return false;
    }
    std::memset(mem, 0, bytes);
    detail::state = {};
    detail::state.random = 0x7113a579bcefd6a1ull;
    auto* file = static_cast<File*>(mem);
    file->header = {{'T','L','S','M','O','T','3','8'}, 1, sizeof(Sample), slots,
                    0, session, 0, 0, 0, 0, 0};
    detail::fd = fd;
    detail::file = file;
    return true;
}

inline void submit(const Sample& sample) noexcept {
    auto* file = detail::file;
    if (!file || !sample.frame) return;
    auto& h = file->header;
    auto& s = detail::state;
    ++h.total_draws;
    if (sample.flags & 1) ++h.total_flagged;
    if (sample.flags & 2) ++h.total_repaired;
    if (!std::isfinite(sample.score)) return;

    unsigned slot = h.used;
    // Shared repairs also need to survive a long session. Keep the
    // direct-suspect counter separate for comparison with older traces.
    if (sample.flags & (1u | 2048u)) {
        // Retain the latest flagged events. On eviction, promote strong
        // ones from this ring to the all-session peak heap by index.
        if (s.next >= detail::recent) {
            slot = s.latest[s.next % detail::recent];
            const float score = file->samples[slot].score;
            if (s.peaks.accepts(score)) {
                const unsigned free = s.peaks.spare();
                s.peaks.retain(score, slot);
                slot = free;
            }
        }
        s.latest[s.next++ % detail::recent] = slot;
    } else if (!(sample.flags & 2) && sample.score > 0 && s.near.accepts(sample.score)) {
        if (s.near.full()) slot = detail::control(s.near.spare());
        s.near.retain(sample.score, slot);
    } else {
        slot = detail::control();
        if (slot == slots) return;
    }
    detail::write(slot, sample);
}
} // namespace tls_motion_log

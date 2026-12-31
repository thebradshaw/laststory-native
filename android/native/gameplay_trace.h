#pragma once
#include "texture_stats.h"
#include "draw_trace.h"
#include "trace_activity.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// The renderer supplies monotonic counters independent of the HUD's reporting
// boundaries. Store differences per picture so a skipped midpoint, an extra
// replay or a shader learned during one pass survives in the capture.
struct TlsTraceWork {
    uint64_t frame = 0;
    std::array<uint64_t, 16> steps{};
    uint64_t shader_us = 0, mid_us = 0, render_us = 0;
    uint32_t gpu_flags = 0;
    bool cut = false;
    TlsDrawStats draws{};
};

namespace tls_trace {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using Ns = std::chrono::nanoseconds;
constexpr uint32_t capacity = 16384;
static_assert(capacity == DrawTrace::slots);
enum Flag : uint32_t {
    Middle = 1, Evicted = 2, Swapped = 4, Scheduled = 8, Invalid = 16,
    Sample = 32, Adaptive = 64, Failed = 128, Mark = 256,
    PairPacing = 512, Spaced = 1024, Recovered = 2048,
    GpuPacing = 4096, RealFlush = 8192, PressureSkip = 16384, FenceChecked = 32768,
    FencePending = 65536, HighPriority = 131072, GpuDebt = 262144
};

// Little-endian wire format shared with the desktop reader. All instants
// are relative to session startup. Zero indicates an unavailable event.
struct Header {
    char magic[8];
    uint32_t version, header_bytes, stride, slots;
    uint64_t last;
    uint32_t performance, graphics;
    uint64_t session;
    // "EV22" at +48 enables the guest-state fields and upload streaming
    // flag. Older files leave this tag empty and use full-width counters.
    uint8_t reserved[80];
};
// Version 2 uses the unused upper halves of four bounded values and
// the upper word of render_us. All other field offsets match version 1.
inline constexpr uint16_t Transitions = 256, CutAdjusted = 512, NextRefresh = 1024,
                          MidpointPacing = 2048, MidpointShift = 4096,
                          ProtectTargets = 8192, ExtendedTarget = 16384, EglInvalid = 32768;
struct Picture {
    uint64_t id, game, enqueue, begin, due, target, blit_end, swap_begin, swap_end;
    uint64_t gpu, latch, display, evict, egl_id, period, refresh;
    uint32_t flags;
    uint16_t depth_in, activity, depth_out, tex_wait_us;
    // EV22 only: links and learned at +144/+148 carry the low and high
    // halves of the event ID in their upper 16 bits. Fallback at +152
    // carries GuestFlag bits in its high byte. Counters saturate below.
    uint32_t draws, links, learned, fallback, shader_us;
    uint32_t cuts, behind, matched, refused, place;
    uint16_t width, storage_us, height, upload_us;
    uint32_t segment;
    uint32_t loose, ghosts, leap, far, added, mid_us, queue_us, idle_us;
    uint64_t anchor, latency;
    uint32_t render_us, upload_kib;
    uint64_t observed;
};
static_assert(sizeof(Header) == 128 && offsetof(Header, session) == 40);
static_assert(offsetof(Header, reserved) == 48 && offsetof(Picture, links) == 144 &&
              offsetof(Picture, learned) == 148 && offsetof(Picture, fallback) == 152);
static_assert(sizeof(Picture) == 256 && offsetof(Picture, flags) == 128 && offsetof(Picture, anchor) == 224);
struct Ring { Header header; Picture pictures[capacity]; };
inline constexpr size_t bytes = sizeof(Ring);
static_assert(bytes == 128 + 256 * capacity);

struct Ticket { uint64_t id = 0; bool mark = false; };
// Open once before the renderer and close after its workers stop. Surface
// replacement keeps the same ID sequence but starts a new timing segment.
inline Ring* ring{};
inline int fd = -1;
inline Time zero{};
inline uint32_t segment{};
inline std::string directory;
inline TlsTraceWork previous;
// Producer only. Normal timing traces (including benchmarks) keep rolling.
inline uint64_t clip_limit{};
inline std::atomic<bool> bookmark{}, high_rate_hint{};
// C051 packs the delivery interval, EGL target correction (bits 32..55,
// +8 ms bias, zero means inactive), 125 us buffer units (56..62), and a
// surface request (63). M052 uses bit 31 for the 128th unit and bit 30
// for guest VI fallback during compensation. Bit 29 is reserved. The
// sampler rejects intervals over 500 ms, so all values fit in bits 0..28.
// Saturate the original field at 127 to keep bit 63 independent of lead.
inline constexpr uint64_t interval_mask = (uint64_t{1} << 29) - 1;
inline constexpr uint64_t fallback_vi = uint64_t{1} << 30;
inline constexpr uint64_t full_cushion = uint64_t{1} << 31;
inline uint64_t cadence_data(Ns lead, bool aligned, Ns shift, bool vi_fallback = false) {
    const auto offset = aligned ? uint64_t(shift.count() + 8'000'000) : 0;
    const auto units = uint64_t(std::clamp<int64_t>(lead.count() / 125'000, 0, 128));
    return (uint64_t(high_rate_hint.load(std::memory_order_relaxed)) << 63) |
           (std::min<uint64_t>(units, 127) << 56) | (offset << 32) |
           (units == 128 ? full_cushion : 0) | (vi_fallback ? fallback_vi : 0);
}
inline Ns cadence_offset(const Picture& p) {
    const auto n = (p.observed >> 32) & 0xffffff;
    return n ? Ns(int64_t(n) - 8'000'000) : Ns::zero();
}
inline std::mutex writer;
inline bool active() { return ring != nullptr; }
inline bool visuals() { return active() && (ring->header.performance & 1024); }
inline bool rolling() { return visuals() && (ring->header.performance & 32768); }
inline uint64_t stamp(Time t) {
    return t > zero ? uint64_t(std::chrono::duration_cast<Ns>(t - zero).count()) : 0;
}
inline uint64_t stamp_ns(int64_t monotonic) {
    return monotonic > 0 ? stamp(Time{Ns(monotonic)}) : 0;
}
inline void finish() {
    activity_start(false);
    draw_trace.finish();
    if (ring) munmap(ring, bytes);
    ring = nullptr;
    if (fd >= 0) ::close(fd);
    fd = -1;
}
inline bool start(const std::string& dir, unsigned perf, unsigned graphics) {
    if (active() || (perf & (64|128|512)) || !(graphics & 8) || (graphics & 1024)) return false;
    directory = dir;
    const int root = ::open(dir.c_str(), O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
    if (root < 0) return false;
    fd = openat(root, "frames.bin", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    struct flock lock{};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    struct stat st{};
    // The launcher holds a shared lock during an explicit export. Never
    // truncate a live file. Reserve all space before mapping to avoid SIGBUS
    // on a first write when the device is nearly full.
    const bool ok = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_nlink == 1 &&
        fcntl(fd, F_SETLK, &lock) == 0 && ftruncate(fd, 0) == 0 && posix_fallocate(fd, 0, bytes) == 0;
    if (ok) unlinkat(root, "scenes.bin", 0);
    ::close(root);
    if (!ok) { finish(); return false; }
    auto mem = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) { finish(); return false; }
    ring = static_cast<Ring*>(mem);
    // Touch pages at setup, outside the frame loop. No per-frame file
    // opens, compression or text formatting.
    std::memset(mem, 0, bytes);
    zero = Clock::now();
    const auto session = uint64_t(std::chrono::duration_cast<Ns>(zero.time_since_epoch()).count());
    ring->header = {{'T','L','S','F','R','M','1','5'}, 2, sizeof(Header), sizeof(Picture), capacity,
                    0, perf, graphics, session, {'E','V','2','2',0,0,0,0,'C','0','5','1','M','0','5','2'}};
    previous = {};
    clip_limit = 0;
    textures = {};
    activity_start(true);
    segment = 0;
    bookmark.store(false);
    return true;
}

inline uint32_t bounded(uint64_t value) { return uint32_t(std::min<uint64_t>(value, UINT32_MAX)); }

// Record glitch freezes its images on the first Mark. The offline viewer
// joins those images to their timing IDs. Keep the same IDs even if the
// player carries on for longer than one timing ring. Called once under
// writer, with room left for the clip tail even on a badly stalled GPU.
inline uint64_t clip_last_picture(uint64_t mark) {
    constexpr uint64_t lead = 256, tail = 128;
    uint64_t first = mark > lead ? mark - lead : 1;
    // A skipped read can push the 200-image history further back. Include
    // the three pending PBOs. Only look at the small timing records.
    unsigned samples = 0;
    for (uint64_t n = 1; n < mark && n < capacity - tail; ++n) {
        const Picture& p = ring->pictures[(mark - n - 1) % capacity];
        if (!(p.flags & Sample)) continue;
        first = std::min(first, mark - n);
        if (++samples == 200 + 3) break;
    }
    return first + capacity - 1;
}

inline Ticket enqueue(const TlsTraceWork& work, Time now, unsigned depth, int w, int h, bool mid, bool adaptive,
                      uint64_t guest = guest_state.load(std::memory_order_relaxed)) {
    if (!active()) return {};
    if (clip_limit && ring->header.last >= clip_limit) {
        // In-flight EGL timestamps can still update their own pictures.
        if (!ring->header.reserved[4]) std::memcpy(ring->header.reserved + 4, "HOLD", 4);
        return {};
    }
    const Ticket ticket{ring->header.last + 1, bookmark.exchange(false, std::memory_order_relaxed)};
    const auto delta = [&](unsigned i) {
        return bounded(work.steps[i] >= previous.steps[i] ? work.steps[i] - previous.steps[i] : 0);
    };
    Picture p{};
    p.id = ticket.id;
    p.game = work.frame;
    p.enqueue = stamp(now);
    p.activity = activity_take();
    // EV22 records whether any of this picture's transfers used the unpack ring.
    p.upload_kib = std::min(bounded(textures.uploaded / 1024 + (textures.uploaded % 1024 != 0)), 0x7fffffffu)
                 | (textures.streamed ? 0x80000000u : 0);
    p.tex_wait_us = TextureWork::micros(textures.wait_ns);
    p.storage_us = TextureWork::micros(textures.storage_ns);
    p.upload_us = TextureWork::micros(textures.upload_ns);
    p.flags = textures.take() | work.gpu_flags | (mid ? Middle : 0u) | (adaptive ? Adaptive : 0u) | (ticket.mark ? Mark : 0u);
    p.depth_in = depth;
    p.draws = delta(0);
    p.links = std::min(delta(1), 0xffffu) | (uint32_t(guest) << 16);
    p.learned = std::min(delta(2), 0xffffu) | (uint32_t(guest) & 0xffff0000u);
    p.fallback = std::min(delta(3), 0xffffffu) | (uint32_t(guest >> 32) << 24);
    p.shader_us = bounded(work.shader_us);
    p.cuts = delta(4); p.behind = delta(5); p.matched = delta(6); p.refused = delta(7); p.place = delta(8);
    p.width = w; p.height = h; p.segment = segment;
    p.loose = delta(9); p.ghosts = delta(10); p.leap = delta(11); p.far = delta(12); p.added = delta(13);
    p.mid_us = bounded(work.mid_us); p.queue_us = delta(14); p.idle_us = delta(15);
    p.render_us = bounded(work.render_us);
    draw_trace.record(ticket.id, p.game, previous.draws, work.draws);
    previous = work;
    std::lock_guard guard(writer);
    if (ticket.mark && !clip_limit && rolling()) clip_limit = clip_last_picture(ticket.id);
    ring->pictures[(ticket.id - 1) % capacity] = p;
    std::atomic_thread_fence(std::memory_order_release);
    ring->header.last = ticket.id;
    return ticket;
}

// A late EGL result is associated by picture ID, including across wrap.
// Never hold this tiny lock across a driver call or a condition wait.
template<class F>
inline void update(uint64_t id, F edit) {
    if (!id || !active()) return;
    std::lock_guard guard(writer);
    auto& p = ring->pictures[(id - 1) % capacity];
    if (p.id == id) edit(p);
}
inline void evict(uint64_t id, Time now) {
    update(id, [&](Picture& p) { p.evict = stamp(now); p.flags |= Evicted; });
}
inline void displayed(uint64_t id, uint64_t egl, int64_t time, int64_t gpu, int64_t latch,
                      bool egl_invalid = false) {
    update(id, [&](Picture& p) {
        p.egl_id = egl;
        p.display = stamp_ns(time);
        if (p.display) {
            p.gpu = gpu <= time ? stamp_ns(gpu) : 0;
            p.latch = latch <= time ? stamp_ns(latch) : 0;
        } else {
            p.flags |= Invalid;
            // A failed or expired query is distinct from EGL reporting
            // that this particular presentation event never occurred.
            if (egl_invalid) p.activity |= EglInvalid;
        }
    });
}
} // namespace tls_trace

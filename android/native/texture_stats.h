#pragma once
#include <algorithm>
#include <cstdint>
#include <chrono>
#include "trace_activity.h"

// Producer thread only. Preserve the original 256-byte recording layout.
// Flags 19..24 count storage allocations and 25..31 count 128 KiB blocks
// of submitted texture data, rounded up. Both fields saturate.
namespace tls_trace {
struct TextureWork {
    uint64_t allocations = 0, uploaded = 0;
    uint64_t wait_ns = 0, storage_ns = 0, upload_ns = 0;
    bool streamed = false;
    static uint16_t micros(uint64_t ns) {
        return uint16_t(std::min<uint64_t>(ns / 1000, UINT16_MAX));
    }
    uint32_t take() {
        const uint64_t units = uploaded / 131072 + (uploaded % 131072 != 0);
        const uint32_t bits = (uint32_t(std::min<uint64_t>(allocations, 63)) << 19)
                            | (uint32_t(std::min<uint64_t>(units, 127)) << 25);
        *this = {};
        return bits;
    }
};
inline thread_local TextureWork textures;

// Measure host costs only while recording. No GPU waits or timer queries.
class TextureTimer {
    using Clock = std::chrono::steady_clock;
    uint64_t& value;
    Clock::time_point begin;
public:
    explicit TextureTimer(uint64_t& dst) : value(dst),
        begin(activity_enabled.load(std::memory_order_relaxed) ? Clock::now() : Clock::time_point{}) {}
    ~TextureTimer() {
        if (begin != Clock::time_point{})
            value += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count();
    }
};
}

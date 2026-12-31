#pragma once
#include <atomic>
#include <cstdint>

namespace tls_trace {
// Guest activity since the last picture entered the queue. The guest can
// run ahead of the renderer, so these are observations, not scene labels.
enum Activity : uint16_t {
    ThpDecode = 1, EventUpdate = 2, TitleUpdate = 4, LoadingRequest = 8,
    BlockingRead = 16, CampDraw = 32, BlackMaskDraw = 64, MovieUpdate = 128
};

inline std::atomic<bool> activity_enabled{false};
inline std::atomic<uint16_t> activity_bits{0};

// The game thread publishes the latest foreground sequence and field mode
// together. Enqueue samples them without accessing guest memory. The guest
// can be ahead of the renderer, particularly across a loading transition.
enum GuestFlag : uint8_t {
    Sampled = 1, Foreground = 2, Accelerated = 4, Eligible = 8,
    FieldMode = 16, Cinematic = 32, SteadyClock = 64
};
inline std::atomic<bool> cadence_sampling{false};
inline std::atomic<uint64_t> guest_state{0};
inline void guest_sample(uint32_t id, bool active, bool fast, bool eligible, bool field, bool cinematic) {
    const uint8_t flags = Sampled | (active ? Foreground : 0) |
        (active && fast ? Accelerated : 0) | (active && eligible ? Eligible : 0) |
        (field ? FieldMode : 0) | (cinematic ? Cinematic : 0);
    guest_state.store((uint64_t(flags) << 32) | (active ? id : 0), std::memory_order_relaxed);
}

inline void activity_start(bool enabled) {
    guest_state.store(0, std::memory_order_relaxed);
    activity_bits.store(0, std::memory_order_relaxed);
    activity_enabled.store(enabled, std::memory_order_relaxed);
}

inline void activity_note(Activity bit) {
    if (activity_enabled.load(std::memory_order_relaxed))
        activity_bits.fetch_or(bit, std::memory_order_relaxed);
}

inline uint16_t activity_take() {
    return activity_bits.exchange(0, std::memory_order_relaxed);
}
} // namespace tls_trace

#pragma once
#include <chrono>
#include <cstddef>

// The single-context Smooth 60 presenter. Use the same integer period as
// hw_vi_field_period() for the supported NTSC disc (525 x 429 at 13.5 MHz).
// Keep a running deadline so an occasional late swap needn't slow the clock.
class TlsFramePacer {
    using Time = std::chrono::steady_clock::time_point;
    static constexpr auto period = std::chrono::nanoseconds(16'683'333);
    static constexpr auto catch_up = std::chrono::milliseconds(4);
    Time last_swap{}, phase{}, ready{}, desired_time{};
    bool swapped = false, running = false;

public:
    bool due(Time now, bool has_picture, bool new_retrace, bool draw_pending) const {
        if (!has_picture)
            return new_retrace && (!swapped || now - last_swap > std::chrono::milliseconds(100));
        // Let the renderer reach the game's pending GXWaitDrawDone first.
        if (draw_pending && swapped && now - last_swap < std::chrono::milliseconds(50)) return false;
        return !running || now >= ready;
    }

    // Called immediately before present(), with the queue depth before pop.
    void started(Time now, bool has_picture, std::size_t queued = 0) {
        last_swap = now;
        swapped = true;
        if (!has_picture) return;  // Window keep-alive. Leave the next real picture due.
        // Forget a missed slot after a long stall or a cut. Small delays
        // carry forward on the old timeline, bounded to avoid rapid bursts.
        if (!running || now >= phase + period) phase = now;
        running = true;
        // Give SurfaceFlinger a short, fixed scheduling margin. A late
        // wake-up spends it rather than shifting every subsequent deadline.
        // Never hold an already-late image for an extra frame.
        desired_time = phase + std::chrono::milliseconds(6);
        if (desired_time < now) desired_time = now;
        phase += period;
        // A normal game frame supplies two pictures. If more await, drain
        // the backlog gradually rather than calling swap twice in a row.
        if (queued >= 3) phase -= std::chrono::milliseconds(2);
        const auto earliest = now + period - catch_up;
        ready = phase < earliest ? earliest : phase;
    }

    Time desired() const { return desired_time; }

    // SDL's interruptible wait takes integer ms. Preserve at least the
    // last 0.25 ms for the precise wait, and keep polling events.
    static int coarse_wait_ms(double left) {
        return left >= 4.25 ? 4 : left >= 1.25 ? int(left - 0.25) : 0;
    }

    double wait_ms(Time now) const {
        if (!running || now >= ready) return 0;
        return std::chrono::duration<double, std::milli>(ready - now).count();
    }
};

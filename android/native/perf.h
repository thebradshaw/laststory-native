#pragma once
#include "gpu_queue.h"
#include "display_stats.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>

// The launcher can disable the HUD independently of the one-line log.
void tls_perf_overlay(bool enabled, bool trial = false);

#ifdef __ANDROID__
void tls_shader_progress(int ready, bool warming);
#endif
bool tls_trial_active();

// Successful, distinct presentations. Never count the same XFB twice.
struct TlsOutputStats {
    float scale = 1;
    bool interpolate = false;
    uint64_t frames = 0, middle = 0, dropped = 0, behind = 0, cuts = 0;
    uint64_t learned=0, fallback=0, shader_ns=0, gaps=0;
    double max_gap_ms=0, max_swap_ms=0;
    uint64_t intervals = 0, short_intervals = 0, late_intervals = 0, scheduled = 0;
    TlsDisplaySample scanout{};
    double refresh_hz = 0;
    uint64_t thread_drops = 0, prepared = 0, consecutive_skips = 0;
    bool adaptive = false, pair_pacing = false, steady_hold = false;
    uint64_t spaced = 0, recovered = 0, steady_frames = 0, aligned_frames = 0;
    unsigned peak_cushion_us = 0;
    bool gpu_pacing = false, high_priority = false, transitions = false, midpoint_pacing = false;
    bool protect_targets = false;
    uint64_t early_flushes = 0, pressure_skips = 0, fence_checks = 0, fence_pending = 0;
    double matched_hz = 0;
    unsigned peak_queue = 0;
    double error_ms = 0;
};

// Measure the gap between completions of distinct swaps. Keep the previous
// time across report boundaries. A window keep-alive isn't a new picture.
struct TlsGapClock {
    using Time = std::chrono::steady_clock::time_point;
    Time last{};
    bool valid = false;
    static unsigned threshold(bool smooth) { return (smooth || tls_trial_active()) ? 25 : 50; }
    static double period_ms(bool smooth) { return (smooth || tls_trial_active()) ? 16.683333 : 33.366666; }

    void observe(TlsOutputStats& s, Time start, Time end, bool fresh, bool smooth) {
        using Ms = std::chrono::duration<double, std::milli>;
        s.max_swap_ms = std::max(s.max_swap_ms, Ms(end - start).count());
        if (!fresh) return;
        if (valid) {
            const double ms = Ms(end - last).count();
            s.max_gap_ms = std::max(s.max_gap_ms, ms);
            if (ms > threshold(smooth)) ++s.gaps;
            const double target = period_ms(smooth);
            ++s.intervals;
            if (ms < target * .75) ++s.short_intervals;
            if (ms > target * 1.25) ++s.late_intervals;
            s.error_ms += ms > target ? ms - target : target - ms;
        }
        last = end;
        valid = true;
    }
};

// Owned by the SDL render loop. All durations are wall time except for the
// separate OS CPU counters. Game waits and renderer times can overlap.
struct TlsFramePerf {
    using Duration = std::chrono::steady_clock::duration;
    Duration render{}, present{}, readback{};

    // Eight non-overlapping portions of renderer wall time in nanoseconds.
    std::array<uint64_t, 8> steps{};
    TlsFramePerf();
    void report(double seconds, uint64_t frames, uint64_t total_draws, uint64_t total_links,
                const TlsOutputStats& output, const TlsGpuQueue::Stats& gpu);

private:
    bool rate_requested = false;
    uint64_t legacy = 0, restartGroups = 0, fallback = 0;
    uint64_t draws = 0, links = 0, pieces = 0, calls = 0, idle, queued, app_cpu, render_cpu;
};

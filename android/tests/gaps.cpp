#include "perf.h"
#include <cassert>
#include <cstdio>
static bool trial;
bool tls_trial_active() { return trial; }

int main() {
    using namespace std::chrono_literals;
    auto t = TlsGapClock::Time{};
    TlsGapClock clock;
    TlsOutputStats s;
    clock.observe(s, t, t+3ms, true, true);
    clock.observe(s, t+5ms, t+21ms, false, true); // keepalive
    clock.observe(s, t+24ms, t+28ms, true, true);
    assert(s.gaps == 0 && s.max_gap_ms == 25 && s.max_swap_ms == 16);
    assert(s.intervals == 1 && s.late_intervals == 1 && !s.short_intervals);
    assert(s.error_ms > 8.31 && s.error_ms < 8.32);
    s = {}; // fresh report, still remember the last picture
    clock.observe(s, t+111ms, t+117ms, true, true);
    assert(s.gaps == 1 && s.max_gap_ms == 89 && s.max_swap_ms == 6);
    clock = {}; // discard pause
    clock.observe(s, t+5s, t+5s, true, false);
    clock.observe(s, t+5s+33ms, t+5s+34ms, true, false);
    assert(s.gaps == 1 && s.max_gap_ms == 89 && TlsGapClock::threshold(false) == 50);
    trial = true;
    clock.observe(s, t+5s+66ms, t+5s+67ms, true, false);
    assert(s.gaps == 2 && TlsGapClock::threshold(false) == 25);
    assert(s.intervals == 3 && s.late_intervals == 2 && !s.short_intervals);
    s = {};
    clock = {};
    // Exactly 60 intervals per second can hide alternating 8 and 25 ms gaps.
    for (int i = 0; i <= 60; ++i) {
        auto when = t + std::chrono::nanoseconds(16683333LL * i) - (i % 2 ? 8ms : 0ms);
        clock.observe(s, when, when, true, true);
    }
    assert(s.intervals == 60 && s.short_intervals == 30 && s.late_intervals == 30);
    assert(!s.gaps && s.error_ms > 479.99 && s.error_ms < 480.01);
    std::puts("PASS   Gap telemetry skips repeats and handles mode, pause and report boundaries");
}

// Deterministic compositor estimates and wake-up jitter. No sleeping or GPU.
#include "display_clock.h"
#include "frame_selection.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace std::chrono;
using Time = TlsDisplayClock::Time;
constexpr auto tick = nanoseconds(16'683'333);
constexpr auto start = Time{} + 7300s;
static const auto display = reinterpret_cast<EGLDisplay>(1);
static const auto surface = reinterpret_cast<EGLSurface>(2);
static const char* extensions = "EGL_A  EGL_ANDROID_get_frame_timestamps EGL_B";
static bool proc = true, enable = true, fail = false, enabled = false;
static int queries = 0, errors = 0;
static EGLnsecsANDROID deadline, interval, latency;

static EGLBoolean EGLAPIENTRY timing(EGLDisplay d, EGLSurface s, EGLint count,
                                    const EGLint* names, EGLnsecsANDROID* values) {
    assert(d == display && s == surface && enabled && count == 3);
    assert(names[0] == EGL_COMPOSITE_DEADLINE_ANDROID &&
           names[1] == EGL_COMPOSITE_INTERVAL_ANDROID &&
           names[2] == EGL_COMPOSITE_TO_PRESENT_LATENCY_ANDROID);
    ++queries;
    values[0] = deadline;
    values[1] = interval;
    values[2] = latency;
    return fail ? EGL_FALSE : EGL_TRUE;
}

extern "C" {
EGLint eglGetError() { ++errors; return EGL_BAD_SURFACE; }
const char* eglQueryString(EGLDisplay d, EGLint what) {
    assert(d == display && what == EGL_EXTENSIONS);
    return extensions;
}
EGLBoolean eglSurfaceAttrib(EGLDisplay d, EGLSurface s, EGLint name, EGLint value) {
    assert(d == display && s == surface && name == EGL_TIMESTAMPS_ANDROID && value == EGL_TRUE);
    enabled = enable;
    return enabled ? EGL_TRUE : EGL_FALSE;
}
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* name) {
    assert(!std::strcmp(name, "eglGetCompositorTimingANDROID"));
    return proc ? reinterpret_cast<__eglMustCastToProperFunctionPointerType>(timing) : nullptr;
}
}

static void predict(Time now, nanoseconds step, nanoseconds delay = 8ms) {
    const auto origin = start + 4ms;
    const auto index = now < origin ? 0 : 1 + (now - origin) / step;
    deadline = (origin + index * step).time_since_epoch().count();
    interval = step.count();
    latency = delay.count();
}

static void fallback() {
    TlsDisplayClock clock;
    clock.init(EGL_NO_DISPLAY, surface, start);
    assert(!clock.synced());
    clock.init(display, EGL_NO_SURFACE, start);
    assert(!clock.synced());
    auto saved = extensions;
    extensions = "EGL_ANDROID_get_frame_timestamps2 EGL_XEGL_ANDROID_get_frame_timestamps";
    clock.init(display, surface, start);
    assert(!clock.synced());
    extensions = saved;
    proc = false;
    clock.init(display, surface, start);
    assert(!clock.synced());
    proc = true;
    enable = false;
    clock.init(display, surface, start);
    assert(!clock.synced() && !queries && errors == 1);
    enable = true;
    fail = true;
    clock.init(display, surface, start);
    assert(!clock.synced() && clock.refresh_hz() == 0 && errors == 2);
    fail = false;
    assert(clock.due() <= start);
    for (int i = 0; i < 3600; ++i) {
        const auto ideal = start + tick * i;
        const auto now = ideal + microseconds(i * 487 % 2000);
        assert(clock.due() <= now);
        assert(clock.begin(now, 1) == ideal + 5ms);
        assert(clock.due() == ideal + tick);
    }
    assert(queries == 1); // Do not keep calling a broken extension.
    const auto late = clock.due() + 12ms;
    assert(clock.begin(late, 4) == late && clock.due() >= late + 10ms);
    const auto resume = clock.due() + 10s;
    assert(clock.begin(resume, 1) == resume + 5ms && clock.due() == resume + tick);
}

static void cadence(int hz) {
    const auto step = nanoseconds(1'000'000'000 / hz);
    predict(start, step);
    TlsDisplayClock clock;
    clock.init(display, surface, start);
    assert(clock.synced() && std::abs(clock.refresh_hz() - hz) < .001);
    assert(clock.due() <= start);
    const auto initial_queries = queries;
    Time previous{}, first{};
    for (int i = 0; i < 72'000; ++i) {
        const auto now = i ? clock.due() + microseconds(i * 431 % 2100) : start;
        predict(now, step);
        const auto target = clock.begin(now, i % 2 ? 1 : 2);
        assert(clock.synced() && target >= now && target <= now + 24ms);
        assert(clock.due() >= now + 10ms && clock.due() <= now + 35ms);
        if (!i) first = target;
        else {
            const auto delta = target - previous;
            assert(delta % step == 0ns);
            assert(delta / step == tick / step || delta / step == tick / step + 1);
        }
        // 20 minutes without rounded-refresh drift, including occasional
        // extra refreshes needed to follow 59.94 on exact 60/120 Hz panels.
        assert(abs(target - (first + i * tick)) <= step / 2);
        previous = target;
    }
    assert(queries > initial_queries && queries - initial_queries < 2500);
}

// A midpoint arriving 8 ms late used to leave just 10 ms before the real
// picture. Compare identical arrivals with 0.15 and with the pair guard.
static void pair_pacing() {
    for (auto step : {16'666'666ns, 8'333'333ns, 0ns}) {
        for (auto delay : {12ms - 1ns, 12ms + 0ns, 25ms + 0ns}) {
            for (bool adaptive : {false, true}) for (bool protect : {false, true}) {
                TlsDisplayClock clock;
                if (step.count()) predict(start, step, delay);
                clock.init(display, step.count() ? surface : EGL_NO_SURFACE, start, adaptive, protect);
                const bool paired = adaptive && protect;
                assert(clock.pair_pacing() == paired);
                clock.begin(start, 2);
                assert(!clock.guarded() && !clock.rephased());
                const auto late = clock.due() + 8ms;
                clock.begin(late, 2);
                const bool guard = paired && (!step.count() || delay >= 12ms);
                assert(clock.guarded() == guard && !clock.rephased());
                assert(clock.due() - late == (guard ? 15ms : 10ms));
                assert(clock.due() - clock.prepare() == (adaptive ? 3ms : 0ms));
                // The guard clears as the scheduled phase catches up.
                for (int i = 0; i < 8; ++i) clock.begin(clock.due(), 1);
                assert(!clock.guarded() && !clock.rephased());
            }
        }
    }

    // A blocked swap returns 4 ms after a compositor deadline. At 20 ms
    // compositor latency the prior slot's target is still 15 ms ahead.
    for (auto step : {16'666'666ns, 8'333'333ns}) {
        for (auto delay : {20ms - 1ns, 20ms + 0ns}) {
            for (unsigned depth : {1u, 2u, 3u}) for (bool protect : {false, true}) {
                TlsDisplayClock clock;
                predict(start, step, delay);
                clock.init(display, surface, start, true, protect);
                clock.begin(start, depth);
                assert(!clock.rephased());
                const auto late = start + 4ms + 4 * step + 4ms;
                const auto target = clock.begin(late, depth);
                const bool recover = protect && delay >= 20ms && depth >= 2;
                assert(clock.rephased() == recover);
                if (recover) {
                    assert(target == late + 15ms && clock.due() == late + 15ms);
                    assert(clock.guarded());
                } else {
                    assert(target > late + 20ms && target <= late + 24ms);
                }
                assert(clock.begin(clock.due(), 2) > target && !clock.rephased());
            }
        }
    }

    // A 15 ms floor would break the short slots in fractional cadence.
    for (int hz : {90, 144}) {
        const auto step = nanoseconds(1'000'000'000 / hz);
        predict(start, step, 25ms);
        TlsDisplayClock current, prior;
        current.init(display, surface, start, true);
        prior.init(display, surface, start, true, false);
        bool short_slot = false;
        for (int i = 0; i < 180; ++i) {
            const auto now = i ? current.due() : start;
            predict(now, step, 25ms);
            assert(current.begin(now, 2) == prior.begin(now, 2));
            assert(!current.guarded() && !current.rephased() && current.due() == prior.due());
            if (i && current.due() - now < 15ms) short_slot = true;
        }
        assert(short_slot);
    }
    std::puts("PASS   adaptive pair spacing, latency and queue thresholds, timer and fractional cadence");
}

static void smooth_recovery() {
    // Neither a shallow display pipeline nor a fractional panel should
    // change. Also check the legacy switches and the missing-EGL timer.
    for (auto step : {0ns, 16'666'666ns, 8'333'333ns, 11'111'111ns, 6'944'444ns}) {
        for (bool adaptive : {false, true}) for (bool protect : {false, true}) {
            for (auto delay : {12ms - 1ns, 12ms + 0ns, 25ms + 0ns}) {
                if (step.count()) predict(start, step, delay);
                TlsDisplayClock a, b;
                const auto window = step.count() ? surface : EGL_NO_SURFACE;
                a.init(display, window, start, adaptive, protect);
                b.init(display, window, start, adaptive, protect, true);
                assert(a.begin(start, 2) == b.begin(start, 2));
                assert(a.due() == b.due());
                const auto late = a.due() + 8ms;
                assert(a.begin(late, 2) == b.begin(late, 2));
                if (adaptive && protect && (!step.count() || (a.matched().count() && delay >= 12ms))) {
                    assert(a.guarded() && b.guarded());
                    assert(a.due() == late + 15ms && b.due() == late + 15'500us);
                } else {
                    assert(a.due() == b.due() && !b.guarded());
                }
            }
        }
    }

    // A 25 ms pipeline can look back 10 ms. More reported latency can
    // extend the window up to 11 ms. Use even periods for exact slot ties.
    for (auto step : {16'666'666ns, 8'333'334ns}) {
        for (auto delay : {20ms, 25ms, 26ms, 27ms}) for (auto extra : {-1ns, 0ns}) {
            const auto limit = std::min(11ms, delay - 15ms);
            predict(start, step, delay);
            TlsDisplayClock clock;
            clock.init(display, surface, start, true, true, true);
            clock.begin(start, 2);
            const auto latch = start + 4ms + 6 * step;
            const auto late = latch + limit + extra;
            auto target = clock.begin(late, 2);
            const auto expected = latch + (extra.count() ? 0ns : step) + delay - 1ms;
            assert(target == std::min(expected, late + 24ms));
            assert(target >= late + 14ms);
            if (extra.count()) {
                assert(clock.rephased() && clock.guarded());
                assert(clock.due() == late + 15'500us);
            }
            // The guard must converge without repeatedly resetting the
            // clock while the queue is still full.
            for (int i = 0; i < 20; ++i) {
                const auto next = clock.begin(clock.due(), 3);
                assert(next > target && !clock.rephased());
                target = next;
            }
            assert(!clock.guarded());
        }
    }
    std::puts("PASS   smooth recovery, 15.5 ms spacing, 14 ms headroom and no chained resets");
}

static void discontinuities() {
    TlsDisplayClock clock;
    for (auto bad : {EGLnsecsANDROID(EGL_TIMESTAMP_PENDING_ANDROID),
                     EGLnsecsANDROID(EGL_TIMESTAMP_INVALID_ANDROID),
                     std::numeric_limits<EGLnsecsANDROID>::max()}) {
        for (auto field : {&deadline, &interval, &latency}) {
            predict(start, 8ms);
            *field = bad;
            clock.init(display, surface, start);
            assert(!clock.synced());
        }
    }
    predict(start, 8ms);
    deadline -= 1'000'000'000;
    clock.init(display, surface, start);
    assert(!clock.synced());
    clock.begin(start, 1);
    Time now = start + 1s;
    for (auto step : {8ms, 16ms, 11ms, 7ms}) {
        predict(now, step, 30ms);
        const auto target = clock.begin(now, 1);
        assert(clock.synced() && std::abs(clock.refresh_hz() - 1000. / step.count()) < .001);
        assert(target == now + 24ms);
        assert(clock.due() >= now + 10ms && clock.due() < now + 35ms);
        now += 1s;
    }
    // Slow swaps and an overfull queue must not accumulate unbounded debt
    // or drain in a burst when the caller's stall ends.
    for (int i = 0; i < 500; ++i) {
        predict(now, 8ms);
        const auto target = clock.begin(now, 4);
        assert(target >= now && target <= now + 24ms);
        assert(clock.due() >= now + 10ms && clock.due() < now + 35ms);
        now = i < 250 ? std::max(clock.due(), now + 24ms) : clock.due();
    }
    deadline = EGL_TIMESTAMP_PENDING_ANDROID;
    clock.begin(now + 1s, 1);
    assert(!clock.synced());
    clock.init(display, EGL_NO_SURFACE, now);
    assert(!clock.synced() && clock.due() <= now);
}

static void rate_changes() {
    // Android may change the display mode mid-scene or briefly return no
    // estimate. Don't queue a timestamp earlier than the preceding picture.
    TlsDisplayClock clock;
    predict(start, 8ms);
    clock.init(display, surface, start);
    Time previous{};
    for (int i = 0; i < 3600; ++i) {
        const auto now = i ? clock.due() : start;
        const int mode = (i / 43) % 4;
        const int hz[] = {60, 90, 120, 144};
        predict(now, nanoseconds(1'000'000'000 / hz[mode]), mode % 2 ? 1ms : 23ms);
        if (i % 120 < 6) deadline = EGL_TIMESTAMP_PENDING_ANDROID;
        const auto target = clock.begin(now, i % 11 ? 2 : 3);
        assert(target > previous && target >= now && target <= now + 24ms);
        assert(clock.due() >= now + 10ms && clock.due() <= now + 40ms);
        previous = target;
    }
}

// Reproduce cadence drift with the production clock and VI override.
// Synthetic compositor + 30 Hz producer of pairs, not a device trace.
// The Android estimate can remain nominal while the actual panel drifts.
struct Result { int gaps = 0, drops = 0, lost = 0, broken = 0; };

static Result simulate(bool adaptive, nanoseconds scan, nanoseconds nominal,
                       bool inject, int count = 7200, unsigned seed = 0) {
    struct Picture { bool mid; int seq; };
    std::array<Picture, 3> queue{};
    unsigned n = 0;
    Result result;
    TlsDisplayClock clock;
    const Time origin = start + 6ms;
    auto prediction = [&](Time now) {
        const auto next = now < origin ? 0 : 1 + (now - origin) / scan;
        deadline = (origin + next * scan).time_since_epoch().count();
        interval = nominal.count();
        latency = 8'000'000;
    };
    prediction(start);
    clock.init(display, surface, start, adaptive);
    tls_vi::publish(clock.matched());
    auto producer = start, readyAt = start;
    Time last{};
    nanoseconds delayed[4]{};
    int seq = 0, lastSeq = -1;
    bool previousReal = false;
    auto offset = [&](int pair) {
        // Timing perturbations, not purported per-picture samples. 0.13
        // logged averages of 11.5 to 21.3 ms for rendering a full pair.
        if (!inject) return 0us;
        return microseconds((pair * 613 + seed * 443) % 9801);
    };
    producer += offset(0);
    for (int i = 0; i < count; ++i) {
        auto now = std::max(readyAt, clock.prepare());
        if (!n) now = std::max(now, producer);
        auto jitter = inject ? microseconds((i * 431 + seed * 433) % 1800) : 0us;
        now += jitter;
        bool evicted = false;
        while (producer <= now) {
            if (n == queue.size()) {
                unsigned j = tls_evict(queue, adaptive && evicted);
                evicted = true;
                for (++j; j < n; ++j) queue[j-1] = queue[j];
                --n;
                ++result.drops;
            }
            queue[n++] = {seq % 2 == 0, seq};
            ++seq;
            if (seq % 2) producer += 200us;
            else producer += 2 * tls_vi::period(tick) - 200us + offset(seq/2) - offset(seq/2 - 1);
        }
        assert(n);
        const auto item = queue[0];
        assert(lastSeq < item.seq);
        if (previousReal && !item.mid) ++result.broken;
        previousReal = !item.mid;
        lastSeq = item.seq;
        const auto due = clock.due();
        const auto when = std::max(now, due);
        prediction(when);
        const auto target = clock.begin(when, n);
        tls_vi::publish(clock.matched());
        for (unsigned j = 1; j < n; ++j) queue[j-1] = queue[j];
        --n;
        const auto swap = std::max(due, now + 420us);
        // Driver back pressure can hold the next dequeue after submission.
        // Use observed max swap costs, varying phase relative to arrivals.
        auto stall = 380us;
        if (inject) {
            const int k = (i + seed) % 1254;
            if (k == 658) stall = 34800us;
            if (k == 895) stall = 7800us;
            if (k == 1024) stall = 44200us;
        }
        readyAt = swap + stall;
        const auto earliest = std::max(swap, target - 8ms);
        const auto latch = origin + ((earliest - origin + scan - 1ns) / scan) * scan;
        const auto shown = std::max(last + scan, latch);
        if (i && shown - last > 25ms) {
            ++result.gaps;
            result.lost += static_cast<int>((shown-last)/scan - 1);
        }
        if (i > 4) clock.observe(delayed[i % 4]);
        delayed[i % 4] = shown - last;
        last = shown;
    }
    tls_vi::publish({});
    return result;
}

static void panel_lock() {
    constexpr auto nominal = 16'666'667ns;
    for (const auto scan : {nominal, 16'646'667ns}) {
        auto before = simulate(false, scan, nominal, false);
        auto after = simulate(true, scan, nominal, false);
        std::printf("Simulated %lld ns, 7200 pictures, long display gaps %d -> %d, drops %d -> %d\n",
                    (long long)scan.count(), before.gaps, after.gaps, before.drops, after.drops);
        assert(before.gaps > 0 && !after.gaps && !after.drops);
    }
    for (const auto s : {16'683'333ns, 16'666'667ns, 8'333'333ns, 16'646'667ns}) {
        tls_vi::PanelPeriod rate;
        rate.set_refresh(s);
        tls_vi::publish(rate.matched());
        assert(tls_vi::period(tick) == (s < 12ms ? 2*s : s));
        assert(tls_vi::period(20ms) == 20ms);
        for (int i=0; i < 32; ++i) rate.observe(33ms);
        assert(rate.matched() == tls_vi::period(tick));
        for (int i=0; i < 32; ++i) rate.observe(16'646'667ns);
        assert(rate.matched() == 16'646'667ns);
        rate.set_refresh(11'111'111ns);
        tls_vi::publish(rate.matched());
        assert(!rate.matched().count() && tls_vi::period(tick) == tick);
    }
    for (auto invalid : {0ns, nanoseconds(16ms), nanoseconds(17ms), nanoseconds(2s)}) {
        tls_vi::publish(invalid);
        assert(tls_vi::period(tick) == tick);
    }
    Result reference{};
    for (bool adaptive : {false, true}) {
        Result totals;
        for (unsigned phase=0; phase<60; ++phase) {
            const auto r = simulate(adaptive, 16'646'667ns, nominal, true, 1254, phase);
            totals.gaps += r.gaps;
            totals.drops += r.drops;
            totals.lost += r.lost;
            totals.broken += r.broken;
        }
        std::printf("Synthetic stalls, 60 phase offsets, %s: gaps %d, missed slots %d, drops %d, consecutive real pictures %d\n",
                    adaptive ? "adaptive" : "fixed", totals.gaps, totals.lost, totals.drops, totals.broken);
        if (!adaptive) reference = totals;
        else {
            assert(totals.gaps < reference.gaps && totals.lost < reference.lost);
            assert(totals.drops <= reference.drops && totals.broken < reference.broken);
        }
    }
}

static void scene_transitions() {
    for (auto step : {16'666'666ns, 8'333'333ns, 11'111'111ns, 6'944'444ns}) {
        const bool matched = step == 16'666'666ns || step == 8'333'333ns;
        for (bool active : {false, true}) {
            // Eligible cut, backlog, old picture, late submit, ordinary pair.
            for (int mode = 0; mode < 5; ++mode) {
                TlsDisplayClock c;
                predict(start, step, 8'333'333ns);
                c.init(display, surface, start, true, true, true, active);
                c.begin(start, 1, true, start);
                assert(!c.cut_adjusted());
                const auto due = c.due();
                const auto now = due + (mode == 3 ? 4ms : 0ms);
                const auto t = c.begin(now, mode == 1 ? 2 : 1, mode != 4, due - (mode == 2 ? 14ms : 4ms));
                const bool shifted = active && matched && mode == 0;
                assert(c.cut_adjusted() == shifted);
                assert(c.submission() == due + (shifted ? c.matched() : 0ns));
                assert(t >= c.submission() && t <= c.submission() + 24ms);
                if (active && matched) assert(c.due() >= c.submission() + 15500us);
                c.begin(c.due(), 1);
                assert(!c.cut_adjusted());
            }
            if (!matched) continue;
            // A late midpoint with an 8 ms compositor prediction. Select
            // a later 120 Hz latch only after one full refresh of slippage.
            for (auto lateBy : {8ms, 9ms}) for (unsigned depth : {2u, 3u}) {
                TlsDisplayClock c;
                predict(start, step, 8'333'333ns);
                c.init(display, surface, start, true, true, true, active);
                c.begin(start, 2);
                const auto late = c.due() + lateBy;
                c.begin(late, depth);
                const bool advance = active && depth < 3 && lateBy >= step;
                assert(c.advanced_refresh() == advance);
                if (active) assert(c.due() >= late + 15500us);
                else assert(c.due() == late + 10ms);
            }
        }
    }
}

static void late_midpoints() {
    // Three game updates spanning a repeatable 60 Hz latch boundary.
    // Appended real images can already be queued behind a fresh midpoint.
    for (int mode = 0; mode <= 9; ++mode) {
        const auto step = mode == 1 ? 8'333'333ns : 16'666'666ns;
        const auto cycle = 16'666'666ns;
        predict(start, step, mode == 2 ? 35ms - 1ns : 35ms + 0ns);
        TlsDisplayClock c;
        c.init(display, surface, start, true, true, true, true, mode != 3);
        c.begin(start, 1);
        const auto slip = mode == 4 ? -1ns : mode == 5 ? 3ms + 1ns : 1500us + 0ns;
        for (int i = 0; i < 3; ++i) {
            const auto now = start + 4ms + (2 * i + 1) * cycle + slip;
            assert(c.due() <= now);
            const auto old_due = c.due();
            const auto age = mode == 6 && i == 1 ? 1ms + 1ns : 1ms + 0ns;
            const auto depth = mode == 7 ? 3u : mode == 8 ? 2u : 1u;
            const auto request = c.begin(now, depth, false, now - age, true);
            const bool expected = (mode == 0 || mode == 8) && i == 2;
            assert(c.submission() == old_due && c.midpoint_shifted() == expected);
            assert(request >= now && request <= now + 24ms);
            assert(c.due() == now + (expected ? 20000us : 15500us));
            const auto real = c.due();
            c.begin(real, 2, mode == 9 && i == 1, real - 15ms);
            assert(!c.midpoint_shifted() && c.due() > real);
            if (expected) assert(c.due() - real < 25ms);
        }
    }
    std::puts("PASS   midpoint phase correction, timing bounds, backlog and camera cut");
}

// Reproduce a compositor switching between 8.33 and 25 ms predictions
// without changing its 60 Hz cadence. Alternate midpoints and real frames,
// including a stall and recent enqueue times. No extra sleep is allowed.
static void short_display_targets() {
    for (auto step : {16'666'666ns, 16'645'000ns, 11'111'111ns, 8'333'333ns, 6'944'444ns}) {
        for (int mode = 0; mode <= 5; ++mode) {
            const bool adaptive = mode != 1, paired = mode != 2;
            const bool smooth = mode != 3, transitions = mode != 4, mid = mode != 5;
            TlsDisplayClock original, candidate;
            predict(start, step, 25ms);
            original.init(display, surface, start, adaptive, paired, smooth, transitions, mid);
            candidate.init(display, surface, start, adaptive, paired, smooth, transitions, mid, true);
            Time previous{};
            unsigned changed = 0;
            for (int i = 0; i < 1500; ++i) {
                auto now = i ? candidate.due() : start;
                if (i % 2) now += microseconds(i * 591 % 8100);
                if (i == 320) now += 39ms;
                constexpr nanoseconds modes[] = {25ms, 8'333'333ns, 25ms, 41'666'667ns, 12ms,
                                                 12ms - 1ns, 0ns, 25ms};
                predict(now, step, modes[(i / 73) % 8]);
                const auto enqueued = now - 500us;
                const bool cut = i % 159 == 78;
                const auto a = original.begin(now, 1+i%3, cut, enqueued, i%2);
                const auto b = candidate.begin(now, 1+i%3, cut, enqueued, i%2);
                assert(candidate.sampled_latency() == original.sampled_latency());
                assert(!original.extended_target());
                const bool trigger = (mode == 0 || mode == 5) && tls_vi::near_ntsc(step) &&
                    candidate.sampled_latency() > 0ns && candidate.sampled_latency() < 12ms;
                assert(candidate.extended_target() == trigger);
                assert(candidate.due() == original.due() && candidate.prepare() == original.prepare());
                assert(candidate.submission() == original.submission());
                assert(candidate.guarded() == original.guarded() && candidate.rephased() == original.rephased());
                const auto submit = std::max(now, candidate.submission());
                assert(b >= a && b >= submit && b <= submit + 24ms && b > previous);
                if (b != a) ++changed;
                previous = b;
            }
            assert(bool(changed) == ((mode == 0 || mode == 5) && tls_vi::near_ntsc(step)));
        }
    }
    // On a clean, matched 60 Hz stream, the original target is ~12 ms
    // ahead of swap. The new target saturates at 24 ms with no queue growth.
    TlsDisplayClock c;
    predict(start, 16'666'666ns, 8'333'333ns);
    c.init(display, surface, start, true, true, true, true, true, true);
    for (int i = 0; i < 1800; ++i) {
        const auto now = i ? c.due() : start;
        predict(now, 16'666'666ns, 8'333'333ns);
        assert(c.begin(now, 2) == now + 24ms && c.extended_target());
    }
    TlsDisplayClock fallback;
    fallback.init(EGL_NO_DISPLAY, surface, start, true, true, true, true, true, true);
    assert(fallback.begin(start, 1) == start + 5ms && !fallback.extended_target());
    std::puts("PASS   0.21 short display targets, 60/90/120/144 Hz, mode changes, GPU stalls and rollback");
}

// Synthetic presentation timestamps. Keep the old guest/VI bounds, even
// when the compositor temporarily predicts the measured non-NTSC rate.
static void midpoint_headroom() {
    for (bool enabled : {false, true}) {
        TlsDisplayClock c;
        predict(start, 8'333'333ns, 10ms);
        c.init(display, surface, start, true, true, true, true, enabled, true);
        auto feed = [&](int n, nanoseconds slack, unsigned depth) {
            for (int i = 0; i < n; ++i) {
                const auto now = std::max(start, c.due());
                predict(now, 8'333'333ns, 10ms);
                auto last = c.midpoint_lead();
                c.gameplay(true);
                c.begin(now, depth, false, now - slack, i % 2 == 0);
                c.observe(16'482'000ns);
                assert(abs(c.midpoint_lead() - last) <= 250us);
                assert(c.midpoint_lead() >= 0ns && c.midpoint_lead() <= 16ms);
            }
        };
        feed(150, 6ms, 2);
        assert(c.steady() && !c.midpoint_lead().count());
        feed(4, 0ns, 2);
        assert(!c.midpoint_lead().count());
        feed(300, 0ns, 2);
        assert(c.midpoint_lead() == (enabled ? 16ms : 0ms));
        feed(270, 0ns, 3);
        assert(!c.midpoint_lead().count());
        feed(160, 0ns, 1);
        assert(c.midpoint_lead() == (enabled ? 16ms : 0ms));
        feed(340, 14ms, 2);
        assert(!c.midpoint_lead().count());
        feed(60, 0ns, 2);
        c.gameplay(false);
        c.begin(c.due(), 1);
        assert(!c.midpoint_lead().count());
    }
}
static void drifting_panel() {
    constexpr auto nominal = 8'333'333ns, fast = 8'238'514ns;
    constexpr auto short_pair = 16'479'000ns;
    for (int scenario = 0; scenario < 12; ++scenario) {
        TlsDisplayClock c;
        predict(start, nominal, 23ms);
        c.init(display, surface, start, scenario != 8, true, true, true, true, true);
        auto step = nominal;
        auto deliver = [&](nanoseconds observed, bool field = true, bool cut = false) {
            auto now = std::max(c.due(), start);
            predict(now, step, 23ms);
            c.gameplay(field);
            c.begin(now, 2, cut);
            if (observed.count()) c.observe(observed);
        };
        for (unsigned i = 1; i <= 160; ++i) {
            deliver(scenario == 9 ? nominal * 2 : scenario == 10 && (i & 1) ? 0ns : short_pair);
            assert(c.steady() == (i >= 120 && (scenario < 8 || scenario == 11)));
        }
        if (scenario == 11) {
            auto origin = c.sampled_deadline();
            const auto vi = c.guest_period();
            for (int i = 0; i < 16; ++i) {
                deliver(i & 1 ? 8'242'000ns : 24'726'000ns);
                assert(c.steady() && c.sampled_deadline() == origin && c.guest_period() == vi);
            }
            deliver(32'968'000ns);
            for (int i = 0; i < 60; ++i) { deliver(short_pair); assert(c.steady()); }
            for (int i = 0; i < 24; ++i) deliver(32'968'000ns);
            assert(!c.steady()); // Persistent loss of clean singles.
            continue;
        }
        if (scenario >= 8) continue;
        auto origin = c.sampled_deadline();
        step = fast;
        for (int i = 0; i < 38; ++i) {
            auto prev = c.due();
            deliver(short_pair);
            const auto elapsed = c.guest_period().count() ? 2 * nominal : tick;
            origin += elapsed - 2 * nominal;
            assert(c.steady() && c.sampled_interval() == nominal && c.sampled_deadline() == origin);
            assert(c.due() - prev == elapsed);
        }
        assert(c.guest_period().count() == 0 && c.matched() == 2 * nominal);
        switch (scenario) {
        case 0: deliver(short_pair, false); break;
        case 1: deliver(short_pair, true, true); break;
        case 2:
            for (int i = 0; i < 8; ++i) deliver(nominal * 2);
            break;
        case 3:
            for (int i = 0; i < 13; ++i) deliver(0ns);
            break;
        case 4:
            step = 11'111'111ns;
            for (int i = 0; i < 38; ++i) deliver(short_pair);
            break;
        case 5: c.begin(c.due() + 80ms, 2); break;
        case 6:
            fail = true;
            for (int i = 0; i < 38; ++i) deliver(short_pair);
            fail = false;
            break;
        case 7: c.init(display, surface, c.due()); break;
        }
        assert(!c.steady());
    }
    std::puts("PASS   0.5 drift detection, stable submission grid, VI independence and reset");
}

// A 30 Hz producer supplies each pair together. Change the compositor
// estimate independently of the recorded screen intervals for ten minutes.
// The producer advances on the published VI period, never on presenter due().
static void accumulated_drift() {
    for (auto nominal : {8'333'333ns, 8'350'000ns}) {
        for (bool enabled : {false, true}) {
            TlsDisplayClock c;
            predict(start, nominal, 10ms);
            c.init(display, surface, start, true, true, true, true, enabled, true);
            for (int i = 0; i < 150; ++i) {
                const auto now = std::max(start, c.due());
                predict(now, nominal, 10ms);
                c.gameplay(true);
                c.begin(now, 2);
                c.observe(16'482'000ns);
            }
            assert(c.steady());
            const auto base = c.due();
            auto producer = base;
            Time arrival{};
            int fallback = 0;
            for (int i = 0; i < 36'000; ++i) {
                const bool mid = (i & 1) == 0;
                if (mid) arrival = producer - 6ms;
                const auto due = c.due();
                predict(due, i % 120 < 30 ? 8'241'000ns : nominal, 10ms);
                c.gameplay(true);
                c.begin(due, mid ? 2 : 1, false, enabled ? arrival : Time{}, mid);
                assert(c.steady() && c.matched() == 2 * nominal);
                assert(c.submission() == due && c.midpoint_lead() == 0ns);
                tls_vi::publish(c.guest_period());
                const auto vi = tls_vi::period(tick);
                assert(vi == tick || vi == 2 * nominal);
                fallback += vi == tick;
                producer += vi;
                assert(c.due() == (enabled ? producer : base + 2 * nominal * (i + 1)));
                c.observe(16'482'000ns);
            }
            assert(fallback > 8000 && fallback < 10000);
            assert(abs(producer - (base + nominal * 72'000)) > 100ms);
            tls_vi::publish({});
        }
    }
    std::puts("PASS   0.5.2 ten-minute producer drift in both directions, VI fallback and rollback");
}

// Supply actual scan-out timestamps with a four-picture delay. Both
// schedulers see the same producer and same regular/unusual intervals.
// Only one has enough timestamp information to centre a display hint.
static void measured_targets() {
    constexpr auto tick = 8'241'000ns;
    TlsDisplayClock centred, nominal;
    predict(start, 8'333'333ns, 10'333'333ns);
    for (auto* c : {&centred, &nominal})
        c->init(display, surface, start, true, true, true, true, true, true);
    unsigned aligned = 0, three = 0;
    Time previous{}, lastSlot{};
    for (int i = 0; i < 2400; ++i) {
        auto now = std::max(centred.due(), start);
        predict(now, 8'333'333ns, 10'333'333ns);
        auto run = [&](TlsDisplayClock& clock) {
            clock.gameplay(true);
            return clock.begin(now, 2, false, now - 6ms, !(i & 1));
        };
        const auto raw = run(nominal);
        const auto hint = run(centred);
        assert(nominal.submission() == centred.submission());
        assert(nominal.due() == centred.due() && nominal.guest_period() == centred.guest_period());
        assert(hint >= now && hint <= now + 24ms && hint >= previous + 8ms);
        assert(hint - raw == centred.cadence_shift() && abs(hint - raw) <= tick / 2);
        if (centred.cadence_aligned()) {
            ++aligned;
            const auto slot = hint + tick / 2;
            assert((slot - start) % tick == 0ns);
            if (lastSlot != Time{}) {
                assert(slot - lastSlot == tick * 2 || slot - lastSlot == tick * 3);
                three += slot - lastSlot == tick * 3;
            }
            lastSlot = slot;
        } else assert(i < 119);
        previous = hint;
        const auto display = start + tick * ((now - start) / tick - 8);
        const auto interval = i % 89 == 0 ? 4 * tick : 2 * tick;
        nominal.observe(interval);
        centred.observe(interval, display);
    }
    assert(aligned > 2200 && three >= 48 && three <= 54);
    centred.gameplay(true);
    centred.begin(centred.due(), 2, true);
    assert(!centred.cadence_aligned() && !centred.steady());
    std::puts("PASS   0.5.1 measured display targets, independent VI and swap deadlines, bounded lead and reset");
}

int main() {
    fallback();
    for (int hz : {60, 90, 120, 144}) cadence(hz);
    discontinuities();
    rate_changes();
    pair_pacing();
    smooth_recovery();
    panel_lock();
    scene_transitions();
    late_midpoints();
    short_display_targets();
    drifting_panel();
    midpoint_headroom();
    accumulated_drift();
    measured_targets();
    std::puts("PASS   display pacing, 60/90/120/144 Hz, NTSC phase, stalls, EGL fallback and recovery");
}

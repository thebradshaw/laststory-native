// Deterministic time only, with no sleeping, display driver or game data.
#include "frame_pacing.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)
using namespace std::chrono;
using Time = steady_clock::time_point;
constexpr Time epoch{};
constexpr auto tick = nanoseconds(525LL * 429 * 1'000'000'000 / 13'500'000);

static Time next(const TlsFramePacer& p, Time now) {
    const double ms = p.wait_ms(now);
    CHECK(ms >= 0);
    const Time t = now + nanoseconds(std::llround(ms * 1e6));
    if (t > now) CHECK(!p.due(t - 1ns, true, true, false));
    CHECK(p.due(t, true, false, false));
    CHECK(p.wait_ms(t) == 0);
    return t;
}

static void jitter() {
    TlsFramePacer p;
    CHECK(next(p, epoch) == epoch);
    // 20 minutes of pairs. A little lateness on each wakeup must not
    // accumulate into a permanently slower delivery rate.
    for (int i = 0; i < 72'000; ++i) {
        const Time target = epoch + tick * i;
        const auto jitter = microseconds((i * 431) % 2100);
        const Time t = target + jitter;
        CHECK(p.due(t, true, i % 2 == 0, false));
        p.started(t, true, i % 2 ? 1 : 2);
        CHECK(p.desired() == target + 6ms);
        CHECK(next(p, t) == target + tick);
    }
}

static void stalls() {
    TlsFramePacer p;
    p.started(epoch, true);
    // A 10 ms stall is absorbed over three intervals, without a burst.
    auto t = epoch + tick + 10ms;
    for (auto late : {6ms, 2ms, 0ms}) {
        p.started(t, true);
        CHECK(p.desired() >= t && p.desired() <= t + 6ms);
        const auto n = next(p, t);
        CHECK(n - t >= tick - 4ms);
        CHECK((n - epoch) % tick == late);
        t = n;
    }
    CHECK(t == epoch + tick * 4);
    p.started(t, true);
    // No midpoint on a camera cut, then a long compile stall and pause.
    for (auto gap : {2 * tick, nanoseconds(110ms), nanoseconds(20s)}) {
        t += gap;
        CHECK(p.due(t, true, false, false));
        p.started(t, true);
        CHECK(p.desired() == t + 6ms);
        CHECK(next(p, t) == t + tick);
    }
}

static void drain() {
    TlsFramePacer p;
    Time t = epoch, arrival = epoch + 2 * tick;
    int depth = 4;
    for (int i = 0; i < 200; ++i) {
        if (t >= arrival) {
            depth += 2;
            arrival += 2 * tick;
        }
        CHECK(depth > 0 && depth <= 4);
        p.started(t, true, depth);
        --depth;
        const Time n = next(p, t);
        CHECK(n - t >= tick - 4ms);
        if (i > 30) CHECK(depth < 2 && n - t == tick);
        t = depth == 0 && n < arrival ? arrival : n;
    }
}

static void deferred() {
    TlsFramePacer p;
    CHECK(!p.due(epoch, false, false, false));
    CHECK(p.due(epoch, false, true, false));
    p.started(epoch, false);
    CHECK(next(p, epoch) == epoch);
    p.started(epoch, true);
    CHECK(!p.due(epoch + tick, true, true, true));
    CHECK(!p.due(epoch + 50ms - 1ns, true, false, true));
    CHECK(p.due(epoch + 50ms, true, false, true));
    CHECK(!p.due(epoch + 100ms, false, true, false));
    CHECK(!p.due(epoch + 101ms, false, false, false));
    CHECK(p.due(epoch + 101ms, false, true, false));
    p.started(epoch + 101ms, false);
    CHECK(!p.due(epoch + 102ms, false, true, false));
    CHECK(next(p, epoch + 102ms) == epoch + 102ms);
}

int main() {
    for (int us = -2000; us < 35000; ++us) {
        const auto wait = TlsFramePacer::coarse_wait_ms(us / 1000.);
        CHECK(wait >= 0 && wait <= 4);
        CHECK(wait == 0 ? us < 1250 : us >= wait * 1000 + 250);
    }
    jitter();
    stalls();
    drain();
    deferred();
    std::puts("PASS   NTSC cadence, wake jitter, queue recovery, cuts, draw-done waits and keep-alives");
}

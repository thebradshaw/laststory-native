#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>

void tls_freeze_time(bool frozen);

namespace tls_play {
// Only the guest CPU parks. SDL must continue servicing lifecycle events,
// quit, and GPU work that the guest already submitted before a safe point.
inline std::atomic<bool> requested{false}, parked{false};
inline std::atomic<unsigned> resumes{0};
inline std::mutex gate;
inline std::condition_variable changed;

// Suppress each stick independently. A held stick must not swallow
// newly pressed face buttons, including on a pad with idle drift.
struct ReleaseFilter {
    unsigned buttons = 0;
    bool left = false, right = false, lt = false, rt = false;
    template<class Pad> void apply(Pad& pad, bool paused) {
        if (paused) buttons = pad.buttons;
        buttons &= pad.buttons;
        pad.buttons &= ~buttons;
        lt = (paused || lt) && pad.lt > 0;
        rt = (paused || rt) && pad.rt > 0;
        if (lt) pad.lt = 0;
        if (rt) pad.rt = 0;
        auto filter = [paused](bool& held, float& x, float& y) {
            held = (paused || held) && (x*x + y*y > 0.04f);
            if (paused || held) x = y = 0;
        };
        filter(left, pad.lx, pad.ly);
        filter(right, pad.rx, pad.ry);
    }
};

void open_menu(); // SDL thread posts to the Activity

inline void set(bool pause) {
    {
        std::lock_guard lock(gate);
        requested.store(pause);
    }
    if (!pause) changed.notify_one();
}

inline void checkpoint() {
    if (!requested.load()) return;
    // Never hold the UI's gate while acquiring device locks or calling SDL.
    tls_freeze_time(true);
    {
        std::unique_lock lock(gate);
        parked.store(true);
        changed.wait(lock, [] { return !requested.load(); });
        parked.store(false);
    }
    resumes.fetch_add(1);
    tls_freeze_time(false);
}
} // namespace tls_play

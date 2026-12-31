// Android UI thread -> WiiKit guest input thread. The virtual controller
// stays plugged in when the overlay is hidden or a physical pad disconnects.
#include "touch.h"
#include "rt.h"
#include <atomic>
#include <cmath>
#include <mutex>
#ifdef __ANDROID__
#include <jni.h>
#endif

namespace {
constexpr uint32_t a = 0x0010, b = 0x0040, x = 0x0008, y = 0x0020;
std::atomic<uint32_t> swap_pairs{0};
std::mutex lock;
ClassicState live;
constexpr uint32_t left = 0x2000, right = 0x0200, valid = 0xf6ff; // exclude Home and reserved bit
// Retain up to two short presses per button between samples. Consecutive
// presses must be separated by a release so that KPAD reports both edges.
uint32_t pending = 0, second = 0, previous = 0;

void normalize(float& x, float& y) {
    float length = std::hypot(x, y);
    if (!std::isfinite(length)) x = y = 0;
    else if (length > 1) { x /= length; y /= length; }
}
}

void tls_set_controller_swaps(bool ab, bool xy) {
    swap_pairs.store((ab ? a | b : 0u) | (xy ? x | y : 0u), std::memory_order_relaxed);
}

uint32_t tls_controller_buttons(uint32_t buttons) {
    // Only flip a pair when exactly one of its buttons is held.
    const uint32_t held = buttons & swap_pairs.load(std::memory_order_relaxed);
    const uint32_t ab = held & (a | b), xy = held & (x | y);
    if (ab == a || ab == b) buttons ^= a | b;
    if (xy == x || xy == y) buttons ^= x | y;
    return buttons;
}

void tls_touch_input(uint32_t buttons, float lx, float ly, float rx, float ry, bool clear) {
    normalize(lx, ly);
    normalize(rx, ry);
    std::lock_guard guard(lock);
    if (clear) {
        live = {};
        pending = second = previous = 0;
        return;
    }
    buttons &= valid;
    uint32_t pressed = buttons & ~live.buttons;
    second |= pressed & pending;
    pending |= pressed;
    live = {true, buttons, lx, ly, rx, ry};
}

ClassicState tls_touch_state(bool kpad_read) {
    static const bool logged = [] {
        rt_log("Android: player 1 Classic Controller connected, touch and gamepad");
        return true;
    }();
    (void)logged;
    std::lock_guard guard(lock);
    ClassicState result = live;
    result.connected = true;
    if (kpad_read) {
        // When a button was down in the last sample and has since been
        // released and pressed again, give the release one sample first.
        const uint32_t ready = pending & ~previous;
        result.buttons = (live.buttons & ~pending) | ready;
        pending = (pending & ~ready) | second;
        second &= ~ready;
        previous = result.buttons;
    }
    result.lt = result.buttons & left ? 1.f : 0.f;
    result.rt = result.buttons & right ? 1.f : 0.f;
    return result;
}

#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_MainActivity_nativeControllerSwaps(JNIEnv*, jclass, jboolean ab, jboolean xy) {
    tls_set_controller_swaps(ab != JNI_FALSE, xy != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL
Java_org_laststory_nativeport_MainActivity_nativeTouch(
        JNIEnv*, jclass, jint buttons, jfloat lx, jfloat ly, jfloat rx, jfloat ry, jboolean clear) {
    tls_touch_input(static_cast<uint32_t>(buttons), lx, ly, rx, ry, clear != JNI_FALSE);
}
#endif

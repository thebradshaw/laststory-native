// Run the actual WiiKit hooks with no SDL window or attached gamepad.
#include "portable.h"
#include "touch.h"
#include "rt.h"
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

namespace {
constexpr uint32_t status = 0x80042000, scratch = status + 0x100;
}

void test_touch() {
    constexpr uint32_t probe = 0x80041100, read = probe + 4, read_ex = read + 4, raw = read_ex + 4;
    constexpr uint32_t connect = raw + 4, extension = connect + 4, cb = 0x80041200;
    constexpr uint32_t a = 0x10, b = 0x40, up = 1, l = 0x2000, r = 0x0200;
    tls_prepare({{"WPADProbe", probe}, {"KPADRead", read}, {"KPADReadEx", read_ex},
                 {"WPADRead", raw}, {"KPADSetConnectCallback", connect},
                 {"WPADSetExtensionCallback", extension}});
    wpad_install();
    wpad_set_classic(true);
    auto call = [&](uint32_t addr, uint32_t chan = 0, uint32_t buffer = status, uint32_t length = 1) {
        PPCContext c{};
        c.r[3] = chan;
        c.r[4] = buffer;
        c.r[5] = length;
        c.r[6] = scratch;
        c.r[7] = scratch;
        ppc_call_indirect(c, addr);
        return c.r[3];
    };
    auto sample = [&](uint32_t hold, uint32_t press, uint32_t release) {
        assert(call(read) == 1);
        assert(ld8(status + 0x5c) == 2 && ld8(status + 0x5d) == 0);
        assert(ld32(status + 0x60) == hold);
        assert(ld32(status + 0x64) == press);
        assert(ld32(status + 0x68) == release);
    };
    auto input = [](uint32_t buttons) { tls_touch_input(buttons, 0, 0, 0, 0, false); };
    auto axis = [](uint32_t offset) { return std::bit_cast<float>(ld32(status + offset)); };

    // The game waits for the asynchronous connect callback. Register two
    // small guest functions that record channel, result and extension type.
    st32(cb, 0x90670004);       // stw r3,4(r7)
    st32(cb + 4, 0x90870008);   // stw r4,8(r7)
    st32(cb + 8, 0x4e800020);   // blr
    st32(cb + 12, 0x9087000c);  // stw r4,12(r7)
    st32(cb + 16, 0x4e800020);
    for (int i = 4; i <= 12; i += 4) st32(scratch + i, ~0u);
    assert(call(connect, 0, cb) == 0 && call(extension, 0, cb + 12) == 0);
    assert(call(probe) == 0 && ld32(status) == 2);
    for (uint32_t i = 1; i < 4; ++i) {
        assert(call(probe, i) == ~0u && ld32(status) == 253);
        assert(call(read, i) == 0);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(220));
    assert(call(probe) == 0 && ld32(status) == 2);
    assert(ld32(scratch + 4) == 0 && ld32(scratch + 8) == 0 && ld32(scratch + 12) == 2);
    sample(0, 0, 0);

    // A tap entirely between KPAD reads survives camera queries, raw reads,
    // connection probes, other channels and invalid/empty sample requests.
    input(a);
    input(0);
    assert(call(probe) == 0 && video_classic(0).connected);
    call(raw);
    assert(call(read, 1) == 0 && call(read, 0, 0) == 0 && call(read, 0, status, 0) == 0);
    sample(a, a, 0);
    sample(0, 0, a);
    sample(0, 0, 0);
    input(b); input(0); input(b); input(0);
    for (int i = 0; i < 2; ++i) { sample(b, b, 0); sample(0, 0, b); }

    // Multi-touch, direction, analog shoulders, hardware coexistence.
    constexpr uint32_t combo = up | a | l | r;
    tls_touch_input(combo, -.5f, .75f, .25f, 0, false);
    sample(combo, combo, 0);
    assert(axis(0x6c) == -.5f && axis(0x70) == .75f && axis(0x74) == .25f && axis(0x78) == 0);
    assert(axis(0x7c) == 1 && axis(0x80) == 1);
    sample(combo, 0, 0);
    ClassicState pad{true, b, .25f, 0, 0, -1};
    auto mixed = tls_player_one(pad, false);
    assert(mixed.connected && mixed.buttons == (combo | b) && mixed.lt == 1 && mixed.rt == 1);
    assert(mixed.lx == -.5f && mixed.ly == .75f && mixed.rx == 0 && mixed.ry == -1);
    input(l);
    sample(l, 0, combo & ~l);
    assert(axis(0x7c) == 1 && axis(0x80) == 0);
    input(a);
    input(0);
    tls_touch_input(0, 0, 0, 0, 0, true);
    sample(0, 0, l);
    sample(0, 0, 0);
    assert(tls_player_one(pad, true).buttons == b && call(probe) == 0);

    // Only physical buttons swap. Check chords, a held button, and a
    // simultaneous touch on the same label before and after a change.
    constexpr uint32_t x = 0x08, y = 0x20;
    pad.buttons = a | b | x;
    assert(tls_player_one(pad, false).buttons == (a | b | x));
    tls_set_controller_swaps(false, true);
    assert(tls_player_one(pad, false).buttons == (a | b | y));
    input(x);
    assert(tls_player_one(pad, true).buttons == (a | b | x | y));
    input(0);
    assert(tls_player_one(pad, true).buttons == (a | b | y));
    pad.buttons = x | y;
    assert(tls_player_one(pad, false).buttons == (x | y));
    pad.buttons = y;
    assert(tls_player_one(pad, true).buttons == x);
    for (bool ab : {false, true}) {
        for (bool xy : {false, true}) {
            tls_set_controller_swaps(ab, xy);
            pad.buttons = a | x | up;
            assert(tls_player_one(pad, false).buttons == ((ab ? b : a) | (xy ? y : x) | up));
            pad.buttons = b | y;
            assert(tls_player_one(pad, false).buttons == ((ab ? a : b) | (xy ? x : y)));
            input(a | x);
            assert(tls_player_one(pad, true).buttons == (a | x | (ab ? a : b) | (xy ? x : y)));
            input(0);
            pad.buttons = a | b | x | y;
            assert(tls_player_one(pad, true).buttons == pad.buttons);
        }
    }
    tls_set_controller_swaps(false, false);
    pad.buttons = y;
    assert(tls_player_one(pad, true).buttons == y);

    // KPADReadEx uses the same latch. The two sticks saturate radially.
    tls_touch_input(0xffff, 3, 4, 0, -2, false);
    assert(call(read_ex) == 1 && ld32(scratch) == 0);
    assert(ld32(status + 0x60) == 0xf6ff && axis(0x6c) == .6f && axis(0x70) == .8f && axis(0x78) == -1);
    tls_touch_input(0, 0, 0, 0, 0, true);
    sample(0, 0, 0xf6ff);
    assert(call(connect, 0, 0) == cb && call(extension, 0, 0) == cb + 12);
    wpad_set_classic(false);
    tls_prepare({});
    std::puts("PASS   Classic Controller callbacks, WPAD/KPAD, short taps, sticks, hardware and reset");
}

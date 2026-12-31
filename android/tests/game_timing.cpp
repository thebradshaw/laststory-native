// From the repository root, after staging WiiKit with android/build.py:
// rt=build/android/stage/wiikit/runtime
// c++ -std=c++20 -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -I"$rt" -Iandroid/native -DTLS_STATIC_GAME android/tests/game_timing.cpp "$rt/mem.cpp" -o /tmp/tls-timing
// /tmp/tls-timing
#include "mem.h"
#include "rt.h"
#include <cassert>

// Use the actual game-layer routines in isolation, without installing the rest
// of the game's hooks. The simulated hardware must never be accessed.
RtGameLayer::RtGameLayer(const char*, void (*)()) {}
uint8_t* g_mem = nullptr;
uint32_t ppc_io_read(uint32_t, int) { std::abort(); }
void ppc_io_write(uint32_t, uint32_t, int) { std::abort(); }
#include "../../tools/tls.cpp"

int main() {
    assert(mem_init());
    std::set<unsigned> timers;
    std::ifstream config("config/counters60.txt");
    for (unsigned id, address; config >> std::dec >> id >> std::hex >> address; )
        timers.insert(id);
    assert(timers.size() == 14);
    constexpr uint32_t gfx = 0x80020000;
    st32(kSda - 0x67E0, gfx);
    static unsigned events = 0;
    o_event = [](PPCContext&) { ++events; };
    PPCContext c{};
    unsigned channel = 0;
    for (bool native : {false, true, false}) {
        tls_android_timing(native);
        const unsigned ticks = native ? 2 : 1;
        assert(want_fps == 30 * ticks);
        assert(tls_speed(0x802F0988u) == 1.0 / ticks);
        assert(tls_unspeed() == ticks);
        st32(gfx + 0xCC, 1);
        every_retrace();
        assert(ld32(gfx + 0xCC) == (native ? 0 : 1));
        events = 0;
        for (g_update = 0; g_update < want_fps; ++g_update) {
            every_other<&o_event>(c);
            for (unsigned id = 0; id < kSites; ++id) {
                const bool skip = native && (g_update & 1) && timers.contains(id);
                assert(tls_count(id, 1, 0) == (skip ? 0u : 1u));
                assert(tls_count(id, -1u, 0) == (skip ? 0u : -1u));
            }
        }
        assert(events == 30);

        // Hold/tap thresholds should represent the same durations in both modes.
        auto press = [&](uint32_t buttons) {
            ClassicState pad{};
            pad.buttons = buttons;
            trigger_buttons(channel, pad);
            return pad.buttons;
        };
        constexpr uint32_t zl = 0x80, l = 0x2000;
        g_aim_frame = g_menu_frame = g_update;
        assert(press(zl) == 0);
        g_update += 2 * ticks;
        assert(aiming() && in_menu());
        ++g_update;
        assert(!aiming() && !in_menu());
        assert(press(0) == l);
        g_update += 3 * ticks;
        assert(press(0) == 0);
        g_menu_frame = g_update;
        assert(press(zl) == 0);
        g_update += 7 * ticks - 1;
        assert(press(zl) == 0);
        ++g_update;
        assert(press(zl) == zl);
        ++channel;
    }
    std::puts("PASS   Native 60 speed, retrace, 14 counters, event cadence, trigger timing and reset");
}

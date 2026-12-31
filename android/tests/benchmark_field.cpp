#include <cassert>
#include <cstdint>
#include <cstdio>
#include <unordered_map>

// Unexpected reads, including reads beyond MEM1/MEM2, must fail.
static std::unordered_map<uint32_t, uint32_t> guest;
static uint32_t ld32(uint32_t address) { return guest.at(address); }
#include "benchmark_field.h"

int main() {
    using tls_bench::read_field;
    constexpr uint32_t game = 0x90010000, options = 0x80010000;
    auto inactive = [] {
        auto field = read_field();
        assert(!field.cutscene && !field.normal && !field.can_press);
    };
    for (auto p : {0u, 0xffffffffu, 0x817ffffcu, 0x93fffffcu, game + 1}) {
        guest[0x8087f430] = p;
        inactive();
    }
    guest[0x8087f430] = game;
    guest[game] = 0;
    inactive();
    guest[game] = 0x8078a3d0;
    guest[game + 0x5538] = 1;
    inactive();
    guest[game + 0x5538] = 0;
    guest[game + 0x54e4] = 6;
    inactive();
    guest[game + 0x54e4] = 8;
    for (auto p : {0u, 0x817ffffcu, 0x93fffffcu, options + 2}) {
        guest[0x8087f9c0] = p;
        assert(read_field().cutscene && !read_field().normal && !read_field().can_press);
    }
    guest[0x8087f9c0] = options;
    guest[options + 0x80] = 1;
    for (auto frame : {0u, 90u, 91u, 0xffffffffu}) {
        guest[game + 0x5650] = frame;
        assert(read_field().can_press == (frame == 91));
    }
    guest[game + 0x5650] = 0;
    guest[options + 0x80] = 2;
    assert(read_field().can_press);
    guest[game + 0x5650] = 120;
    guest[options + 0x80] = 0;
    assert(!read_field().can_press);
    guest[game + 0x54e4] = 0;
    assert(read_field().normal && !read_field().cutscene && !read_field().can_press);
    std::puts("PASS   GameTask loading, cutscene input gating and return to gameplay");
}

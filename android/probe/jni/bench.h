// The processor test shared by the phone check (probe.c) and its PC twin (pcbench.c), so the
// Pixel and the Ally can be compared on the same work. Needs now_s() and <string.h>, <stdlib.h>.
#pragma once
#include <stdint.h>
// A workload shaped like the recompiled game: big-endian loads and stores, integer and
// floating-point work, data-dependent branches, over 8 MB (bigger than the caches).
static uint8_t* g_arena;
#define ARENA (8u << 20)
static uint32_t ld(uint32_t a) { uint32_t v; memcpy(&v, g_arena + (a & (ARENA - 4)), 4); return __builtin_bswap32(v); }
static void st(uint32_t a, uint32_t v) { v = __builtin_bswap32(v); memcpy(g_arena + (a & (ARENA - 4)), &v, 4); }
static double work(int rounds) {
    uint32_t r3 = 0x12345678, r4 = 0x9abcdef0, r5 = 1, addr = 0x1000;
    double f1 = 1.0, f2 = 0.5;
    for (int i = 0; i < rounds; i++) {
        uint32_t v = ld(addr);
        r3 = r3 * 1664525u + v + 1013904223u;
        r4 ^= (r3 >> 13) | (r3 << 19);
        if (r3 & 0x40) { r5 += r4 & 0xff; f1 = f1 * 0.999 + (double)(float)(r5 & 0xffff) * 1e-6; }
        else { r5 -= r3 >> 24; f2 = f2 * 1.0001 - f1 * 1e-7; }
        st(addr ^ 0x2000, r3 + r5);
        addr = (i & 3) ? addr + 4 : (r4 & 0x7ffffc);
    }
    return f1 + f2 + r5;
}
static volatile double g_sink;
// Rounds per millisecond on the calling thread, measured over about `seconds`.
static double bench(double seconds) {
    int rounds = 200000;
    double t0 = now_s(), t;
    long total = 0;
    do { g_sink += work(rounds); total += rounds; t = now_s(); } while (t - t0 < seconds);
    return total / ((t - t0) * 1000.0);
}

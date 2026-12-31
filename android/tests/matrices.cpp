// Disc-free check of the actual registered SSE2 / ARM64 NEON helpers.
// c++ -std=c++20 -ffp-contract=off -O2 -Iwiikit/runtime tools/natives.cpp android/tests/matrices.cpp -o matrices
// On Android use aarch64-linux-android28-clang++ -static with the same arguments.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <vector>
#include "rt.h"

namespace {
PPCFunc concat_hook, point_hook;
int fallbacks;
void fallback(PPCContext&) { ++fallbacks; }
uint32_t seed = 348293;
uint32_t next_word() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
float sample(int round) {
    static constexpr uint32_t special[] = {
        0, 0x80000000, 1, 0x80800000, 0x3f800000, 0xbf800000, 0x7f7fffff,
        0x7f800000, 0xff800000, 0x7fc12345
    };
    uint32_t w = next_word();
    if (round % 8 == 0) return as_f32(special[w % 10]);
    if (round % 8 == 1) return as_f32(w);
    // Exercise normal matrix values with varying exponents, including
    // cancellation around the single-precision rounding boundaries.
    return as_f32((w & 0x807fffffu) | ((117 + (next_word() % 20)) << 23));
}
void check(uint32_t p, float expected) {
    const uint32_t u = ld32(p);
    if (u == as_u32(expected) || (std::isnan(expected) && std::isnan(as_f32(u)))) return;
    std::fprintf(stderr, "matrix mismatch at %08x: expected %08x, got %08x\n", p, as_u32(expected), u);
    std::abort();
}
} // namespace

// Link tools/natives.cpp on its own. Exercise exactly the functions it
// installs, including any fallback it requests for non-RAM addresses.
uint8_t* g_mem;
std::atomic<uint32_t> g_ppc_pending{0};
void ppc_poll(PPCContext&) { std::abort(); }
void rt_log(const char*, ...) { std::abort(); }
uint32_t ppc_io_read(uint32_t, int) { std::abort(); }
void ppc_io_write(uint32_t, uint32_t, int) { std::abort(); }
RtGameLayer::RtGameLayer(const char*, void (*install)()) { install(); }
PPCFunc ppc_hook(const char* name, PPCFunc fn) {
    if (!std::strcmp(name, "PSMTXConcat")) concat_hook = fn;
    if (!std::strcmp(name, "PSMTXMultVec")) point_hook = fn;
    return fallback;
}

int main() {
    assert(concat_hook && point_hook);
    // A virtually reserved prefix lets the real helpers index their normal
    // 32-bit addresses. Only the last 64 KiB is backed by writable memory.
    constexpr uint32_t base = 0x80000000u;
    const size_t span = size_t(base) + 65536;
    g_mem = static_cast<uint8_t*>(mmap(nullptr, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (g_mem == MAP_FAILED || mprotect(g_mem + base, 65536, PROT_READ | PROT_WRITE)) {
        std::perror("matrix test memory");
        return 1;
    }
    PPCContext c{};
    for (int n = 0; n < 8192; n++) {
        const uint32_t a = base + (n & 15), b = base + 128 + ((n * 7) & 15);
        const uint32_t outputs[] = {a, b, a + 4, b + 4, base + 512 + (n & 15)};
        double lhs[12], rhs[12];
        for (int i = 0; i < 12; i++) { lhs[i] = sample(n); rhs[i] = sample(n); }
        for (uint32_t d : outputs) for (bool point : {false, true}) {
            for (int i = 0; i < 12; i++) {
                st32(a + i * 4, as_u32(float(lhs[i])));
                st32(b + i * 4, as_u32(float(rhs[i])));
            }
            c.r[3] = a; c.r[4] = b; c.r[5] = d;
            (point ? point_hook : concat_hook)(c);
            assert(!fallbacks);
            for (int row = 0; row < 3; row++) {
                const double* r = lhs + row * 4;
                if (point) {
                    double xz = rs(r[2] * rhs[2] + rs(r[0] * rhs[0]));
                    double yw = rs(r[3] + rs(r[1] * rhs[1]));
                    check(d + 4 * row, float(xz + yw));
                } else for (int col = 0; col < 4; col++) {
                    double s = rs(rhs[col] * r[0]);
                    s = rs(rhs[4 + col] * r[1] + s);
                    s = rs(rhs[8 + col] * r[2] + s);
                    if (col >= 2) s += (col == 2 ? 0.0 : 1.0) * r[3];
                    check(d + 16 * row + 4 * col, float(s));
                }
            }
        }
    }
    for (int reg = 3; reg <= 5; reg++) {
        c.r[3] = c.r[4] = c.r[5] = base;
        c.r[reg] = 0xc0000000;
        concat_hook(c);
        point_hook(c);
    }
    assert(fallbacks == 6);
    munmap(g_mem, span);
    std::puts("PASS 81,920 matrix and vector calls, overlapping buffers, unaligned data and MMIO fallback");
}

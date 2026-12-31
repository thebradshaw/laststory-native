// Opt-in interpreter microbenchmarks. No disc data or GPU work. Report host
// throughput only. These short, cache-hot loops cannot predict Android FPS.
#include "portable.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace {
constexpr uint32_t code = 0x80060000, data = 0x90010000, ret = 0x4e800020;
constexpr uint32_t count = 256 * 1024;
constexpr uint32_t d(unsigned op, unsigned dst, unsigned a, int imm) {
    return op << 26 | dst << 21 | a << 16 | (imm & 0xffff);
}
constexpr uint32_t op3(unsigned op, unsigned dst, unsigned a, unsigned b, unsigned xo, unsigned c = 0) {
    return d(op, dst, a, (b << 11) | (c << 6) | (xo << 1));
}
constexpr uint32_t loop(unsigned n) {
    return d(16, 16, 0, -4 * int(n)); // bdnz back n words
}

// Keep validation and context setup outside the timed interval. A separate
// address for each kernel allows a cache to stay warm across repetitions.
template<class Verify>
void measure(const char* name, unsigned index, std::initializer_list<uint32_t> words,
             unsigned guest_instructions, Verify verify) {
    using Clock = std::chrono::steady_clock;
    const uint32_t pc = code + index * 0x100;
    uint32_t cursor = pc;
    for (uint32_t w : words) { st32(cursor, w); cursor += 4; }
    std::array<double, 5> samples{};
    for (int rep = -1; rep < int(samples.size()); ++rep) {
        PPCContext c{};
        c.ctr = count;
        c.r[3] = data;
        c.r[1] = data + 0x4000;
        c.lr = 0x80062000;
        const auto t0 = Clock::now();
        tls_call(c, pc);
        double elapsed = std::chrono::duration<double>(Clock::now() - t0).count();
        assert(c.ctr == 0);
        verify(c, pc);
        if (rep >= 0) samples[rep] = elapsed;
    }
    std::sort(samples.begin(), samples.end());
    std::printf("BENCH  %-12s %7.2f ms  %7.1f M guest instructions/s\n",
                name, samples[2] * 1000, guest_instructions / samples[2] * 1e-6);
}
} // namespace

void test_performance(bool fast) {
    const char* enabled = std::getenv("TLS_BENCH");
    if (!enabled || std::strcmp(enabled, "1")) return;
    tls_prepare({});
    if (fast && !tls_accelerate(true)) std::abort();
    std::printf("BENCH  synthetic PowerPC, %s, median of five after warmup\n",
                fast ? "ARM64 blocks" : "interpreter");
    // Sum adjusted input in a ring, conditionally bias odd values, store the result.
    for (unsigned i = 0; i < 256; ++i) st32(data + 4*i, i);
    measure("memory", 0, {
        op3(31, 5, 3, 4, 23),       // lwzx r5,r3,r4
        d(28, 5, 6, 1),             // andi. r6,r5,1
        d(16, 12, 2, 8),            // beq +8
        d(14, 5, 5, 2),             // addi r5,r5,2
        op3(31, 7, 7, 5, 266),      // add r7,r7,r5
        d(36, 7, 3, 1024),          // stw r7,1024(r3)
        d(14, 4, 4, 4),             // addi r4,r4,4
        d(28, 4, 4, 1023),          // andi. r4,r4,1023
        loop(8), ret
    }, 8 * count + count/2 + 1, [](const PPCContext& c, uint32_t) {
        assert(c.r[7] == (count/256) * (255*128 + 256));
        assert(c.r[4] == 0 && c.cr[2] && ld32(data + 1024) == c.r[7]);
    });

    // Two levels of calls with the link register spilled to the stack.
    measure("calls", 1, {
        0x4800000d, loop(1), ret,     // bl +12, bdnz, blr
        0x7c0802a6,                  // mflr r0
        d(36, 0, 1, -4),
        0x48000011,                  // bl +16
        d(32, 0, 1, -4),
        0x7c0803a6, ret,             // mtlr r0, blr
        d(14, 6, 6, 1),
        op3(31, 7, 7, 6, 266), ret
    }, 11 * count + 1, [](const PPCContext& c, uint32_t pc) {
        assert(c.lr == pc + 4 && ld32(c.r[1] - 4) == c.lr);
        assert(c.r[6] == count && c.r[7] == uint32_t(uint64_t(count)*(count+1)/2));
    });

    // Two-component affine transform and accumulation using exact binary
    // fractions. The paired path handles both points in the same instruction.
    constexpr float input[] = {2, -4, 3, .5f, .25f, 5, 1, -2};
    for (unsigned i = 0; i < 8; ++i) st32(data + 4*i, as_u32(input[i]));
    for (unsigned paired = 0; paired < 2; ++paired) {
        unsigned load = paired ? 56 : 48, store = paired ? 60 : 52, fp = paired ? 4 : 59;
        measure(paired ? "paired" : "float", 2 + paired, {
            d(load, 1, 3, 0), d(load, 2, 3, 8),
            d(load, 3, 3, 16), d(load, 4, 3, 24),
            op3(fp, 5, 1, 0, 25, 2), // f5 = f1 * f2
            op3(fp, 5, 4, 5, 29, 3), // f5 = f4 * f3 + f5
            op3(fp, 6, 6, 5, 21),    // f6 += f5
            d(store, 6, 3, 32),
            loop(8), ret
        }, 9 * count + 1, [paired](const PPCContext& c, uint32_t) {
            const float x = 6.25f * count, y = -12.0f * count;
            assert(c.f[6] == x && c.ps1[6] == (paired ? y : x));
            assert(ld32(data + 32) == as_u32(x));
            if (paired) assert(ld32(data + 36) == as_u32(y));
        });
    }
}

// Disc-free differential check of translated code against individual steps.
// From the project root, using the Android NDK's toolchain:
// aarch64-linux-android28-clang++ -std=c++20 -O2 -ffp-contract=off -static -Iwiikit/runtime -Iandroid/native android/tests/arm64.cpp android/native/{step,arm64}.cpp -o test-arm64
// Run on aarch64 Android, or with qemu-aarch64 test-arm64 on Linux.
#include "ppc.h"
#include "arm64.h"
#ifdef TLS_DISPATCH_TEST
#include "portable.h"
void test_performance(bool fast);
void ppc_idle(PPCContext&) { std::abort(); }
#endif
#include "step.h"
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <vector>

uint8_t* g_mem;
std::atomic<uint32_t> g_ppc_pending{0};
uint32_t g_ppc_spr[1024];
void rt_log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}
[[noreturn]] void rt_die(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    va_end(ap);
    std::abort();
}

// The standalone fixtures never call into real hardware or interrupt delivery.
void ppc_poll(PPCContext&) { std::abort(); }
void ppc_syscall(PPCContext&, uint32_t) { std::abort(); }
void ppc_trap(PPCContext&, uint32_t) { std::abort(); }
void ppc_lswx(PPCContext&, int, uint32_t, uint32_t) { std::abort(); }
void ppc_stswx(PPCContext&, int, uint32_t, uint32_t) { std::abort(); }
void ppc_wpar_write(uint32_t) { std::abort(); }
void ppc_mttb(int, uint32_t) { std::abort(); }
void ppc_mtdec(uint32_t) { std::abort(); }
uint32_t ppc_mfdec() { std::abort(); }
uint32_t ppc_lc_dma(uint32_t, uint32_t) { std::abort(); }
uint64_t ppc_timebase() { std::abort(); }
uint32_t ppc_io_read(uint32_t address, int) { rt_die("Unexpected IO read at %08x", address); }
void ppc_io_write(uint32_t address, uint32_t, int) { rt_die("Unexpected IO write at %08x", address); }

namespace {
using U = uint32_t;
using Words = std::vector<U>;
constexpr U nop = 0x60000000, blr = 0x4e800020, data = 0x90040000;
constexpr U base = 0x80010000;
using Scratch = std::array<uint8_t, 1024>;
U seed = 0x3666bacc;
U next() {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
U reg() { return next() % 29; }  // 29-31 reserved for memory addressing
U d(U op, U rd, U ra, U imm) { return op << 26 | rd << 21 | ra << 16 | (imm & 0xffff); }
U x(U op, U rd, U ra, U rb, U xo, U rc = 0) { return d(op, rd, ra, rb << 11 | xo << 1 | rc); }
U fp(U op, U xo) {
    const U a = next() & 31, b = next() & 31, k = next() & 31;
    const U dst = (next() & 1) ? a : b;
    const bool uses_k = (xo >= 10 && xo <= 15 && op == 4) || xo == 23 || xo == 25 || (xo >= 28 && xo <= 31);
    return x(op, dst, a, xo == 25 ? 0 : b, uses_k ? (k << 5) | xo : xo);
}
void setup(PPCContext& c, Scratch& input) {
    for (U i = 0; i < 32; ++i) {
        c.r[i] = next();
        c.cr[i] = next() & 1;
        c.f[i] = double(int32_t(next())) * 0x1p-28;
        c.ps1[i] = double(int32_t(next())) * 0x1p-29;
    }
    c.r[0] = ~0u;
    c.r[1] = (next() & 1) ? 0x80000000u : 0x7fffffffu;
    c.r[2] = 0;
    c.r[3] = next() & 63;
    c.r[29] = next() & 63;
    c.r[30] = data + 512;
    c.r[31] = data + 288;
    c.lr = next(); c.ctr = next(); c.fpscr = next();
    c.xer_so = next() & 1; c.xer_ca = next() & 1; c.xer_ov = next() & 1;
    c.f[0] = -0.; c.ps1[0] = 0.;
    c.f[1] = 16777216.; c.ps1[1] = 1.;
    c.f[2] = -16777216.; c.ps1[2] = -1.;
    for (auto& b : input) b = uint8_t(next());
}

U blocks, active, calls, instructions;
[[noreturn]] void mismatch(const Words& words, U pc, U end, const char* problem, size_t i = 0) {
    std::fprintf(stderr, "ARM64 mismatch: %s, byte %zu, PC %08x -> %08x, seed %08x\n", problem, i, pc, end, seed);
    for (size_t n = 0; n < words.size(); n++) {
        std::fprintf(stderr, "%08x %08x%s\n", pc + U(4 * n), words[n], pc + 4 * n == end ? " < stop" : "");
    }
    std::exit(1);
}
void compare(const Words& words, U pc, U end, const char* field, const void* got, const void* expected, size_t len) {
    if (!std::memcmp(got, expected, len)) return;
    for (size_t i = 0; i < len; ++i) {
        auto a = static_cast<const uint8_t*>(got)[i], b = static_cast<const uint8_t*>(expected)[i];
        if (a == b) continue;
        std::fprintf(stderr, "Got %02x, expected %02x\n", a, b);
        mismatch(words, pc, end, field, i);
    }
}

// Compare the exact prefix consumed, including no-op cold misses. An
// unsupported first word is legal unless this is a required fast path.
U check(Words words, bool required = false, U at = 0, U quant = 0, U memory = data + 512) {
    U pc = at ? at : base + 128 * (blocks + 1);
    ++blocks;
    words.insert(words.end(), {nop, nop, nop});
    const U last = pc + words.size() * 4;
    for (U i = 0; i < words.size(); ++i) st32(pc + 4 * i, words[i]);
    st32(last, blr);
    PPCContext before{};
    Scratch input, actual;
    setup(before, input);
    U runs = 0, best = 0;
    for (U attempt = 0; attempt < 110 && runs < 16; ++attempt) {
        if (runs) setup(before, input);
        before.gqr[3] = quant;
        before.r[30] = memory;
        PPCContext got = before;
        std::memcpy(g_mem + data, input.data(), input.size());
        const U end = tls_arm64_run(got, pc);
        if (end < pc || end > last || (end & 3)) mismatch(words, pc, end, "invalid PC");
        std::memcpy(actual.data(), g_mem + data, actual.size());
        std::memcpy(g_mem + data, input.data(), input.size());
        PPCContext expected = before;
        for (U a = pc; a < end; a += 4) {
            if (!tls_step(expected, a, words[(a - pc) / 4])) mismatch(words, pc, end, "unexpected instruction");
        }
        compare(words, pc, end, "context", &got, &expected, sizeof got);
        compare(words, pc, end, "memory", actual.data(), g_mem + data, actual.size());
        if (pc != end) {
            ++calls; ++runs;
            const U n = (end - pc) / 4;
            instructions += n;
            if (n > best) best = n;
        }
    }
    if (runs) ++active;
    if (required && !runs) mismatch(words, pc, pc, "never entered translated code");
    return best;
}
// The only in-block branch is bdnz to the entry PC. The JIT must
// return at the branch (CTR still intact) if an interrupt is pending.
void counted_loop() {
    constexpr U pc = 0x90010000;
    Words words{d(32, 9, 30, 0), d(14, 9, 9, 1), d(36, 9, 30, 0), d(14, 30, 30, 4), 0x4200fff0};
    for (U i = 0; i < words.size(); ++i) st32(pc + i * 4, words[i]);
    st32(pc + words.size() * 4, blr);
    bool entered = false;
    for (U i = 0; i < 100; i++) {
        PPCContext before{};
        Scratch input, actual;
        setup(before, input);
        before.ctr = i % 37 + 1;
        const bool irq = i >= 55 && i % 2;
        g_ppc_pending.store(irq);
        std::memcpy(g_mem + data, input.data(), input.size());
        PPCContext got = before;
        U end = tls_arm64_run(got, pc);
        std::memcpy(actual.data(), g_mem + data, actual.size());
        if (end == pc) {
            if (entered) mismatch(words, pc, end, "lost counted loop");
            compare(words, pc, end, "cold context", &got, &before, sizeof got);
            compare(words, pc, end, "cold memory", actual.data(), input.data(), input.size());
            continue;
        }
        entered = true;
        if (end != pc + (irq ? 16 : 20)) mismatch(words, pc, end, "branch PC");
        std::memcpy(g_mem + data, input.data(), input.size());
        PPCContext expected = before;
        do {
            for (U j = 0; j < 4; j++) {
                if (!tls_step(expected, pc + 4 * j, words[j])) rt_die("invalid loop fixture");
                ++instructions;
            }
            if (irq) break;
            ++instructions;
        } while (--expected.ctr);
        compare(words, pc, end, "bdnz context", &got, &expected, sizeof got);
        compare(words, pc, end, "bdnz memory", actual.data(), g_mem + data, actual.size());
        ++calls;
    }
    g_ppc_pending.store(0);
    if (!entered) rt_die("never entered counted loop");
    ++blocks;
    ++active;
}
} // namespace

int main() {
    constexpr size_t span = size_t(1) << 32;
    g_mem = static_cast<uint8_t*>(mmap(nullptr, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (g_mem == MAP_FAILED || mprotect(g_mem + 0x80000000, 0x01800000, PROT_READ | PROT_WRITE) ||
        mprotect(g_mem + 0x90000000, 0x04000000, PROT_READ | PROT_WRITE)) {
        std::perror("PPC fixture memory");
        return 1;
    }
    PPCContext dummy{};
    if (tls_arm64_start(false) || tls_arm64_run(dummy, base) != base) rt_die("disabled mode failed");
    if (!tls_arm64_start(true)) rt_die("ARM64 translation unavailable");
    for (U bad : {base + 1, 0x81800000u, 0x94000000u, 0xffffffffu}) {
        for (int i = 0; i < 40; ++i)
            if (tls_arm64_run(dummy, bad) != bad) rt_die("bad PC reached JIT");
    }
    counted_loop();
    // Exact ends of both RAM regions. No speculative read past the last
    // valid word, even without a terminating branch.
    for (U end : {0x81800000u, 0x94000000u}) {
        for (int i = 1; i <= 3; ++i) st32(end - 4 * i, nop);
        U pc = end - 12;
        for (int i = 0; i < 100 && pc != end; ++i) pc = tls_arm64_run(dummy, pc);
        if (pc != end) rt_die("missed end-of-memory block");
    }
    // A reused address must observe a modified word even within a hot block.
    Words modify{d(14, 6, 0, -5), d(14, 7, 6, 1), d(14, 8, 7, 5), d(14, 9, 8, 54)};
    if (check(modify, true, base) < 4) rt_die("incomplete addi block");
    modify[2] = d(14, 8, 7, -13);
    check(modify, true, base);
    modify[1] = blr;
    if (check(modify, false, base) > 1) rt_die("missed new branch");
    if (check({blr})) rt_die("translated a branch");

    // Never carry a cached translation across a device access or overwrite
    // a later word in the block. These must exit precisely at the guarded op.
    for (U op : {32, 36, 48, 54}) {
        Words bus{nop, nop, nop, d(op, 5, 30, 0)};
        if (check(bus, true, 0, 0, 0xcc008000) != 3) rt_die("missed IO guard");
    }
    if (check({nop, nop, nop, d(36, 5, 30, 16)}, true, base + 0x80000, 0, base + 0x80000) != 3)
        rt_die("missed self-modification guard");
    for (U op : {56, 57, 60, 61}) {
        Words gqr{nop, nop, nop, d(op, 4, 30, 0x3000)};
        U pc = base + 0x90000 + op * 128;
        if (check(gqr, true, pc) < 4) rt_die("unexpected float PSQ fallback");
        if (check(gqr, true, pc, 0x00060006) != 3) rt_die("missed GQR guard");
    }

    for (U op : {7, 8, 10, 11, 12, 13, 14, 15, 24, 25, 26, 27, 28, 29}) {
        for (U imm : {0, 1, 32767, 32768, 65535})
            check({d(op, 0, 0, imm), d(op, 12, 1, imm), d(op, 16, 2, imm), d(op, 28, 28, imm)});
    }
    for (U op : {20, 21, 23}) for (U rc : {0, 1}) for (U n = 0; n < 32; n++) {
        check({x(op, 4, 4, n, next() & 1023, rc), x(op, 1, 6, n, 31, rc),
               x(op, 0, 7, n, (24 << 5) | 7, rc), x(op, 2, 1, n, 0, rc)});
    }
    for (U xo : {0, 8, 10, 11, 24, 26, 28, 32, 40, 60, 75, 104, 124, 136, 138, 235, 266, 284,
                 316, 412, 444, 476, 536, 792, 824, 922, 954}) {
        for (U rc : {0, 1}) {
            check({x(31, 4, 4, 3, xo, rc), x(31, 0, 1, 2, xo, rc), x(31, 8, 0, 1, xo, rc),
                   x(31, 28, 2, 1, xo, rc), x(31, 12, 1, 1, xo, rc)});
        }
    }
    for (U spr : {8, 9}) check({x(31, 4, spr, 0, 339), x(31, 5, spr, 0, 467), x(31, 6, spr, 0, 339)});
    for (U op : {32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 48, 49, 50, 51, 52, 53, 54, 55}) {
        check({d(op, 3, 30, 0), d(op, 4, 30, -9), d(op, 5, 31, 21), d(op, 30, 30, 12)});
        check({x(31, 4, 30, 29, 23 + 32 * (op - 32)), d(14, 6, 0, -1)});
    }
    for (U op : {56, 57, 60, 61}) for (U w : {0, 1}) {
        check({d(op, 7, 30, (w << 15) | 0xff8), d(op, 5, 31, (w << 15) | 16), d(op, 1, 30, 0)});
    }
    for (U op : {4, 59, 63}) for (U xo : {18, 20, 21, 25, 28, 29, 30, 31}) {
        for (U i = 0; i < 5; ++i) check({fp(op, xo), fp(op, xo), fp(op, xo), fp(op, xo)});
    }
    for (U op : {4, 63}) check({fp(op, 23), fp(op, 23), fp(op, 23), fp(op, 23)});
    for (U op : {59, 63}) check({fp(op, 22), fp(op, 22), fp(op, 22), fp(op, 22)});
    for (U xo : {10, 11, 12, 13, 14, 15, 40, 72, 136, 264, 528, 560, 592, 624})
        check({fp(4, xo), fp(4, xo), fp(4, xo), fp(4, xo)});
    for (U xo : {0, 12, 32, 40, 72, 136, 264})
        check({fp(63, xo), fp(63, xo), fp(63, xo), fp(63, xo)});

    // Dependency chains with different register overlaps and RAM offsets.
    for (U n = 0; n < 256; n++) {
        Words block;
        for (U i = 0; i < 21; i++) {
            U a = reg(), b = reg(), dest = reg(), off = (next() % 256) - 128;
            switch (next() % 13) {
            case 0: block.push_back(d(32, dest, 30, off)); break;
            case 1: block.push_back(d(36, dest, 30, off)); break;
            case 2: block.push_back(d(11, a & 28, b, next())); break;
            case 3: block.push_back(x(31, dest, a, b, 266)); break;
            case 4: block.push_back(x(31, dest, a, b, 444)); break;
            case 5: block.push_back(x(21, dest, a, b, next() & 1023)); break;
            case 6: block.push_back(d(24, dest, a, next())); break;
            case 7: block.push_back(d(15, dest, a, next())); break;
            case 8: block.push_back(fp(59, 21)); break;
            case 9: block.push_back(fp(4, 29)); break;
            default: block.push_back(d(14, dest, a, next()));
            }
        }
        check(block);
    }
    if (active < 100 || instructions < 10000) rt_die("Insufficient ARM64 coverage");
    std::printf("PASS ARM64: %u/%u blocks translated, %u runs, %u PPC instructions compared\n",
                active, blocks, calls, instructions);
    if (!tls_arm64_blocks()) rt_die("no blocks recorded");
    tls_arm64_start(false);
    if (tls_arm64_blocks() || tls_arm64_run(dummy, base) != base) rt_die("cache reset failed");
#ifdef TLS_DISPATCH_TEST
    // Exercise a nested call deep enough to spill and restore the return
    // stack. The hot path also needs to preserve calls to native hooks.
    constexpr U entry = 0x800a0000, hook = entry + 4096;
    tls_prepare({{"callee", hook}});
    if (!tls_accelerate(true) || !tls_hook("callee", [](PPCContext& c) { c.r[5] += 7; })) std::abort();
    for (unsigned depth = 0; depth < 128; ++depth) {
        U p = entry + depth * 24;
        for (int k = 0; k < 3; ++k) st32(p + 4*k, d(14, 5, 5, 1));
        U target = depth == 127 ? hook : p + 24;
        st32(p + 12, 0x48000001 | (target - (p + 12)));
        st32(p + 16, d(14, 5, 5, 1));
        st32(p + 20, blr);
    }
    for (unsigned i = 0; i < 128; ++i) {
        PPCContext c{};
        tls_call(c, entry);
        if (c.r[5] != 128 * 4 + 7) rt_die("call stack / hook mismatch");
    }
    std::puts("PASS ARM64 dispatcher, 128 nested calls and native hook");
    test_performance(false);
    test_performance(true);
#endif
    munmap(g_mem, span);
}

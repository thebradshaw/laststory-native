// Synthetic instruction-level checks. The host harness has already called
// mem_init(). All scratch data stays inside a small, unused MEM1 interval.
#include "step.h"
#include "ppc.h"
#include <cstdio>
#include <stdexcept>

namespace {
constexpr uint32_t dform(uint32_t op, uint32_t d, uint32_t a, int imm) {
    return (op << 26) | (d << 21) | (a << 16) | (imm & 0xffff);
}
constexpr uint32_t xform(uint32_t op, uint32_t d, uint32_t a, uint32_t b, uint32_t xo, bool rc = false) {
    return dform(op, d, a, (b << 11) | (xo << 1) | rc);
}
constexpr uint32_t special(unsigned d, unsigned spr, bool write) {
    return xform(31, d, spr & 31, spr >> 5, write ? 467 : 339);
}

#define CHECK_STEP(expr) do { if (!(expr)) throw std::runtime_error("PPC: " #expr); } while (false)
} // namespace

void test_step() {
    constexpr uint32_t pc = 0x80004000u, mem = 0x8002A000u;
    PPCContext c{};
    auto run = [&](uint32_t w) { CHECK_STEP(tls_step(c, pc, w)); };

    // Immediate rA=0, aliased destinations, carry in/out and sticky SO.
    c.r[0] = 0xabcdef01;
    run(dform(14, 3, 0, -1));
    CHECK_STEP(c.r[3] == ~0u);
    run(dform(13, 3, 3, 1));
    CHECK_STEP(!c.r[3] && c.xer_ca && c.cr[2]);
    c.r[4] = 0x7fffffffu;
    run(xform(31, 4, 4, 3, 138 | 512, true)); // addeo.
    CHECK_STEP(c.r[4] == 0x80000000u && !c.xer_ca && c.xer_ov && c.xer_so);
    CHECK_STEP(c.cr[0] && c.cr[3]);
    run(xform(31, 5, 3, 3, 266 | 512)); // addo
    CHECK_STEP(!c.xer_ov && c.xer_so);
    run(xform(31, 8, 0, 0, 512)); // mcrxr cr2
    CHECK_STEP(c.cr[8] && !c.xer_so && !c.xer_ov && !c.xer_ca);
    c.r[6] = 0xffffffffu;
    run(xform(31, 7, 4, 6, 491 | 512)); // signed divide exception
    CHECK_STEP(c.r[7] == ~0u && c.xer_ov);

    // Wrapped rotate mask and shift counts >= 32.
    c.r[3] = 0x12345678;
    c.r[4] = 0xaabbccdd;
    run(xform(20, 3, 4, 8, (24 << 5) | 7)); // rlwimi
    CHECK_STEP(c.r[4] == 0x34bbcc12);
    c.r[5] = 32;
    run(xform(31, 3, 4, 5, 24)); // slw
    CHECK_STEP(c.r[4] == 0);
    run(xform(31, 6, 4, 5, 792)); // sraw
    CHECK_STEP(c.r[4] == ~0u && c.xer_ca);

    run(dform(11, 12, 6, 0)); // cmpwi cr3,r6,0
    run(dform(10, 16, 6, 0)); // cmplwi cr4,r6,0
    CHECK_STEP(c.cr[12] && c.cr[17]);
    run(xform(19, 20, 12, 17, 193)); // crxor
    CHECK_STEP(c.cr[20] == 0);
    run(xform(19, 20, 16, 0, 0)); // mcrf
    CHECK_STEP(c.cr[21]);
    run(special(3, 8, true));
    run(special(8, 8, false));
    CHECK_STEP(c.lr == 0x12345678 && c.r[8] == c.lr);

    // Byte order, signed loads, indexed updates, reservations and strings.
    c.r[10] = mem + 8;
    run(dform(37, 10, 10, -8)); // stwu r10,-8(r10) stores the old base
    CHECK_STEP(c.r[10] == mem && ld32(mem) == mem + 8);
    c.r[11] = 4;
    run(xform(31, 3, 10, 11, 183)); // stwux
    CHECK_STEP(c.r[10] == mem + 4 && ld8(mem + 4) == 0x12);
    c.r[9] = mem;
    run(xform(31, 12, 9, 11, 534)); // lwbrx
    CHECK_STEP(c.r[12] == 0x78563412);
    run(dform(42, 12, 9, 0));
    CHECK_STEP(c.r[12] == 0xffff8002u);
    run(xform(31, 12, 9, 11, 20));
    CHECK_STEP(c.reserve == mem + 4 && c.r[12] == 0x12345678);
    run(xform(31, 6, 9, 11, 150, true));
    CHECK_STEP(ld32(mem + 4) == ~0u && c.cr[2]);
    run(xform(31, 31, 9, 5, 597)); // lswi wraps around to r0
    CHECK_STEP(c.r[31] == mem + 8 && c.r[0] == 0xff000000u);
    c.r[30] = 0xc0ffee;
    run(dform(47, 30, 9, 16));
    c.r[30] = c.r[31] = 0;
    run(dform(46, 30, 9, 16));
    CHECK_STEP(c.r[30] == 0xc0ffee && c.r[31] == mem + 8);

    // Single precision broadcasts into both lanes, while double preserves ps1.
    c.f[2] = 16777216.0;
    c.f[3] = 1.0;
    run(xform(59, 4, 2, 3, 21));
    CHECK_STEP(c.f[4] == 16777216.0 && c.ps1[4] == c.f[4]);
    run(xform(63, 4, 2, 3, 21));
    CHECK_STEP(c.f[4] == 16777217.0 && c.ps1[4] == 16777216.0);
    c.f[5] = -2.875;
    run(xform(63, 5, 0, 5, 15)); // fctiwz
    run(xform(31, 5, 9, 11, 983)); // stfiwx
    CHECK_STEP(ld32(mem + 4) == 0xfffffffeu);
    run(xform(63, 3, 0, 0, 38, true)); // mtfsb1.
    CHECK_STEP(c.fpscr == 0x10000000u && c.cr[7]);
    c.f[2] = 2; c.ps1[2] = 3;
    c.f[3] = 4; c.ps1[3] = 5;
    c.f[4] = 6; c.ps1[4] = 7;
    run(xform(4, 2, 2, 3, (4 << 5) | 29)); // ps_madd
    CHECK_STEP(c.f[2] == 16 && c.ps1[2] == 26);
    run(xform(4, 2, 3, 2, 592)); // ps_merge10, destination overlaps source B
    CHECK_STEP(c.f[2] == 5 && c.ps1[2] == 16);

    // GQR3 stores and loads signed bytes at a scale of two.
    c.r[3] = 0x01060106;
    run(special(3, 915, true));
    c.f[6] = -1.5; c.ps1[6] = 100;
    c.r[10] = mem + 16;
    run(dform(61, 6, 10, 0x3ffc)); // psq_stu with negative 12-bit offset
    CHECK_STEP(c.r[10] == mem + 12 && ld16(mem + 12) == 0xfd7f);
    run(dform(56, 7, 10, 0x3000));
    CHECK_STEP(c.f[7] == -1.5 && c.ps1[7] == 63.5);
    c.r[11] = 12;
    run(xform(4, 7, 9, 11, (1 << 9) | (3 << 6) | 38)); // psq_lux W=1
    CHECK_STEP(c.r[9] == mem + 12 && c.f[7] == -1.5 && c.ps1[7] == 1);
    run(xform(4, 0, 9, 11, 1014)); // dcbz_l
    for (unsigned k = 0; k < 32; k += 4) CHECK_STEP(ld32(mem + k) == 0);

    // Branches and unsupported encodings belong to the dispatch loop.
    CHECK_STEP(!tls_step(c, pc, 0));
    CHECK_STEP(!tls_step(c, pc, 0x4e800020)); // blr
    CHECK_STEP(!tls_step(c, pc, 0x48000000)); // b
    CHECK_STEP(!tls_step(c, pc, xform(31, 1, 2, 3, 11 | 512)));
    std::puts("PASS PowerPC arithmetic, condition bits, memory, floating point and paired singles");
}

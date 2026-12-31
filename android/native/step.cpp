// Gekko/Broadway instruction semantics for the interpreter. Keep in step
// with wiikit/ppc.py and wiikit/recomp/emit.py. The shared ppc.h helpers
// provide guest endianness, I/O, rounding and the hardware callbacks.
#include "step.h"
#include "ppc.h"

namespace {
struct Word {
    uint32_t w;
    unsigned op() const { return w >> 26; }
    unsigned d() const { return (w >> 21) & 31; }  // also rS, crbD or TO
    unsigned a() const { return (w >> 16) & 31; }
    unsigned b() const { return (w >> 11) & 31; }
    unsigned fc() const { return (w >> 6) & 31; }
    unsigned xo() const { return (w >> 1) & 1023; }
    unsigned field() const { return d() >> 2; }
    bool record() const { return w & 1; }
    uint32_t base(const PPCContext& c) const { return a() ? c.r[a()] : 0; }
    uint32_t immediate() const { return static_cast<int16_t>(w); }
};

// Only these registers belong to the processor rather than the active thread.
bool shared_spr(unsigned n) {
    return (n >= 920 && n <= 923) || n == 1008 || n == 1009 || n == 1011 || n == 1017;
}
uint32_t read_spr(const PPCContext& c, unsigned n) {
    switch (n) {
    case 1: return mfxer(c);
    case 8: return c.lr;
    case 9: return c.ctr;
    case 22: return ppc_mfdec();
    case 268: return static_cast<uint32_t>(ppc_timebase());
    case 269: return static_cast<uint32_t>(ppc_timebase() >> 32);
    default:
        if (n >= 912 && n <= 919) return c.gqr[n - 912];
        return shared_spr(n) ? g_ppc_spr[n] : c.spr[n];
    }
}
void write_spr(PPCContext& c, unsigned n, uint32_t v) {
    switch (n) {
    case 1: mtxer(c, v); break;
    case 8: c.lr = v; break;
    case 9: c.ctr = v; break;
    case 22: ppc_mtdec(v); break;
    case 284: case 285: ppc_mttb(n - 284, v); break;
    case 921: g_ppc_spr[n] = v; ppc_wpar_write(v); break;
    case 923: g_ppc_spr[n] = ppc_lc_dma(g_ppc_spr[922], v); break;
    default:
        if (n >= 912 && n <= 919) c.gqr[n - 912] = v;
        else if (shared_spr(n)) g_ppc_spr[n] = v;
        else c.spr[n] = v;
    }
}

// D-form and indexed transfers have the same write-back semantics.
// Snapshot the address and perform the transfer before updating rA.
bool transfer(PPCContext& c, Word i, unsigned op, uint32_t ea) {
    const unsigned d = i.d();
    switch (op & ~1u) {
    case 32: c.r[d] = ld32(ea); break;
    case 34: c.r[d] = ld8(ea); break;
    case 36: st32(ea, c.r[d]); break;
    case 38: st8(ea, static_cast<uint8_t>(c.r[d])); break;
    case 40: c.r[d] = ld16(ea); break;
    case 42: c.r[d] = static_cast<int16_t>(ld16(ea)); break;
    case 44: st16(ea, static_cast<uint16_t>(c.r[d])); break;
    case 48: c.f[d] = c.ps1[d] = as_f32(ld32(ea)); break;
    case 50: c.f[d] = as_f64(ld64(ea)); break;
    case 52: st32(ea, as_u32(static_cast<float>(c.f[d]))); break;
    case 54: st64(ea, as_u64(c.f[d])); break;
    default: return false;
    }
    if (op & 1) c.r[i.a()] = ea;
    return true;
}

bool condition(PPCContext& c, Word i) {
    const unsigned d = i.d();
    const bool a = c.cr[i.a()], b = c.cr[i.b()];
    switch (i.xo()) {
    case 0: // mcrf
        for (unsigned k = 0; k < 4; ++k) c.cr[(d & ~3u) + k] = c.cr[(i.a() & ~3u) + k];
        break;
    case 33: c.cr[d] = !(a || b); break;
    case 129: c.cr[d] = a && !b; break;
    case 150: break; // isync
    case 193: c.cr[d] = a != b; break;
    case 225: c.cr[d] = !(a && b); break;
    case 257: c.cr[d] = a && b; break;
    case 289: c.cr[d] = a == b; break;
    case 417: c.cr[d] = a || !b; break;
    case 449: c.cr[d] = a || b; break;
    default: return false;
    }
    return true;
}

bool arithmetic(PPCContext& c, Word i, uint32_t a, uint32_t b) {
    const bool oe = i.xo() & 512;
    uint32_t r;
    bool overflow = false;
    // Subtraction is an add with the left operand complemented. Compute
    // overflow against the actual addends, including the extended forms.
    auto sum = [&](uint32_t x, uint32_t y, uint32_t carry) {
        const uint32_t s = add_ca(c, x, y, carry);
        overflow = ((x ^ s) & (y ^ s)) >> 31;
        return s;
    };
    switch (i.xo() & 511) {
    case 8:   r = sum(~a, b, 1); break;           // subfc
    case 10:  r = sum(a, b, 0); break;            // addc
    case 11:  // mulhwu
        if (oe) return false;
        r = (uint64_t(a) * b) >> 32;
        break;
    case 40:  r = b - a; overflow = ((~a ^ r) & (b ^ r)) >> 31; break;
    case 75:  // mulhw
        if (oe) return false;
        r = (int64_t(int32_t(a)) * int32_t(b)) >> 32;
        break;
    case 104: r = 0u - a; overflow = a == 0x80000000u; break;
    case 136: r = sum(~a, b, c.xer_ca); break;    // subfe
    case 138: r = sum(a, b, c.xer_ca); break;     // adde
    case 200: r = sum(~a, 0, c.xer_ca); break;    // subfze
    case 202: r = sum(a, 0, c.xer_ca); break;     // addze
    case 232: r = sum(~a, ~0u, c.xer_ca); break;  // subfme
    case 234: r = sum(a, ~0u, c.xer_ca); break;   // addme
    case 235: {
        const int64_t product = int64_t(int32_t(a)) * int32_t(b);
        r = static_cast<uint32_t>(product);
        overflow = product != int32_t(r);
        break;
    }
    case 266: r = a + b; overflow = ((a ^ r) & (b ^ r)) >> 31; break;
    case 459: r = divwu(a, b); overflow = b == 0; break;
    case 491: r = divw(a, b); overflow = b == 0 || (a == 0x80000000u && b == ~0u); break;
    default: return false;
    }
    c.r[i.d()] = r;
    if (oe) set_ov(c, overflow);
    if (i.record()) cr0_rc(c, r);
    return true;
}

bool extended(PPCContext& c, uint32_t pc, Word i) {
    const unsigned xo = i.xo(), d = i.d(), spr = i.a() | (i.b() << 5);
    const uint32_t a = c.r[i.a()], b = c.r[i.b()], s = c.r[d];
    const uint32_t ea = i.base(c) + b;
    // lwzx through stfdux use 23 + 32 * (corresponding D-form opcode - 32).
    if ((xo & 31) == 23 && xo <= 759) return transfer(c, i, 32 + (xo >> 5), ea);
    uint32_t r;
    switch (xo) {
    case 0: cr_cmp_s(c, i.field(), int32_t(a), int32_t(b)); return true;
    case 32: cr_cmp_u(c, i.field(), a, b); return true;
    case 4: if (trap_cond(d, a, b)) ppc_trap(c, pc); return true;
    case 19: c.r[d] = mfcr(c); return true;
    case 83: c.r[d] = c.msr; return true;
    case 144: mtcrf(c, (i.w >> 12) & 255, s); return true;
    case 146: ppc_mtmsr(c, s); return true;
    case 210: c.sr[i.a() & 15] = s; return true;
    case 242: c.sr[b >> 28] = s; return true;
    case 339: c.r[d] = read_spr(c, spr); return true;
    case 371: c.r[d] = static_cast<uint32_t>(ppc_timebase() >> (spr == 269 ? 32 : 0)); return true;
    case 467: write_spr(c, spr, s); return true;
    case 512:
        cr_set(c, i.field(), c.xer_so, c.xer_ov, c.xer_ca, false);
        c.xer_so = c.xer_ov = c.xer_ca = 0;
        return true;
    case 595: c.r[d] = c.sr[i.a() & 15]; return true;
    case 659: c.r[d] = c.sr[b >> 28]; return true;

    case 20: c.reserve = ea; c.r[d] = ld32(ea); return true; // lwarx
    case 150: // stwcx. follows the runtime's single guest CPU model
        st32(ea, s);
        cr_set(c, 0, false, false, true, c.xer_so);
        return true;
    case 533: ppc_lswx(c, d, ea, c.xer_bc); return true;
    case 534: c.r[d] = PPC_BSWAP32(ld32(ea)); return true;
    case 597: ppc_lswx(c, d, i.base(c), i.b() ? i.b() : 32); return true;
    case 661: ppc_stswx(c, d, ea, c.xer_bc); return true;
    case 662: st32(ea, PPC_BSWAP32(s)); return true;
    case 725: ppc_stswx(c, d, i.base(c), i.b() ? i.b() : 32); return true;
    case 790: c.r[d] = PPC_BSWAP16(ld16(ea)); return true;
    case 918: st16(ea, PPC_BSWAP16(static_cast<uint16_t>(s))); return true;
    case 983: st32(ea, static_cast<uint32_t>(as_u64(c.f[d]))); return true;
    case 1014: ppc_dcbz(ea); return true;
    case 54: case 86: case 246: case 278: case 306: case 470:
    case 566: case 598: case 854: case 982: return true; // cache and ordering hints

    // Logical and shift instructions use rS as source and rA as destination.
    case 24: r = slw(s, b); break;
    case 26: r = cntlzw(s); break;
    case 28: r = s & b; break;
    case 60: r = s & ~b; break;
    case 124: r = ~(s | b); break;
    case 284: r = ~(s ^ b); break;
    case 316: r = s ^ b; break;
    case 412: r = s | ~b; break;
    case 444: r = s | b; break;
    case 476: r = ~(s & b); break;
    case 536: r = srw(s, b); break;
    case 792: r = sraw(c, s, b); break;
    case 824: r = sraw(c, s, i.b()); break;
    case 922: r = int16_t(s); break;
    case 954: r = int8_t(s); break;
    default: return arithmetic(c, i, a, b);
    }
    c.r[i.a()] = r;
    if (i.record()) cr0_rc(c, r);
    return true;
}

bool floating(PPCContext& c, Word i) {
    const unsigned d = i.d(), xo = i.xo();
    const bool single = i.op() == 59;
    const double a = c.f[i.a()], b = c.f[i.b()], k = c.f[i.fc()];
    // A-form arithmetic occupies the high half of the five-bit opcode
    // range. Every scalar X-form instruction has bit 4 clear.
    if (xo & 16) {
        double r;
        switch (xo & 31) {
        case 18: r = a / b; break;
        case 20: r = a - b; break;
        case 21: r = a + b; break;
        case 22: r = std::sqrt(b); break;
        case 23: if (single) return false; r = a >= 0.0 ? k : b; break;
        case 24: if (!single) return false; r = fres(b); break;
        case 25: r = a * k; break;
        case 26: if (single) return false; r = frsqrte(b); break;
        case 28: r = a * k - b; break;
        case 29: r = a * k + b; break;
        case 30: r = -(a * k - b); break;
        case 31: r = -(a * k + b); break;
        default: return false;
        }
        if (single) fp_single(c, d, r);
        else c.f[d] = r;
    } else {
        if (single) return false;
        switch (xo) {
        case 0: case 32: fcmp(c, i.field(), a, b); return true;
        case 12: fp_single(c, d, b); break; // frsp
        case 14: case 15: c.f[d] = fctiw_bits(c, b, xo == 15); break;
        case 38: c.fpscr |= 0x80000000u >> d; break;
        case 40: c.f[d] = -b; break;
        case 64: { // mcrfs
            const uint32_t v = c.fpscr >> (28 - (i.a() & ~3u));
            cr_set(c, i.field(), (v >> 3) & 1, (v >> 2) & 1, (v >> 1) & 1, v & 1);
            return true;
        }
        case 70: c.fpscr &= ~(0x80000000u >> d); break;
        case 72: c.f[d] = b; break;
        case 134: { // mtfsfi
            const unsigned shift = 28 - 4 * i.field();
            c.fpscr = (c.fpscr & ~(15u << shift)) | (((i.w >> 12) & 15) << shift);
            break;
        }
        case 136: c.f[d] = -std::fabs(b); break;
        case 264: c.f[d] = std::fabs(b); break;
        case 583: c.f[d] = as_f64(0xFFF8000000000000ull | c.fpscr); break;
        case 711: mtfsf(c, (i.w >> 17) & 255, b); break;
        default: return false;
        }
    }
    if (i.record()) cr1_rc(c);
    return true;
}

bool paired(PPCContext& c, Word i) {
    const unsigned xo = i.xo(), d = i.d();
    if (xo == 1014) { // dcbz_l
        ppc_dcbz(i.base(c) + c.r[i.b()]);
        return true;
    }
    if ((xo & 30) == 6) { // psq_lx, psq_lux, psq_stx, psq_stux
        const uint32_t ea = i.base(c) + c.r[i.b()];
        const int w = xo >> 9, gqr = (xo >> 6) & 7;
        if (xo & 1) psq_store(c, d, ea, w, gqr);
        else psq_load(c, d, ea, w, gqr);
        if (xo & 32) c.r[i.a()] = ea;
        return true;
    }
    // Snapshot both lanes before writing either. Merge instructions can
    // overwrite one of their sources and preserve full double precision.
    const double a0 = c.f[i.a()], a1 = c.ps1[i.a()];
    const double b0 = c.f[i.b()], b1 = c.ps1[i.b()];
    const double k0 = c.f[i.fc()], k1 = c.ps1[i.fc()];
    switch (xo) {
    case 0: case 32: fcmp(c, i.field(), a0, b0); return true;
    case 64: case 96: fcmp(c, i.field(), a1, b1); return true;
    case 40: c.f[d] = -b0; c.ps1[d] = -b1; break;
    case 72: c.f[d] = b0; c.ps1[d] = b1; break;
    case 136: c.f[d] = -std::fabs(b0); c.ps1[d] = -std::fabs(b1); break;
    case 264: c.f[d] = std::fabs(b0); c.ps1[d] = std::fabs(b1); break;
    case 528: c.f[d] = a0; c.ps1[d] = b0; break;
    case 560: c.f[d] = a0; c.ps1[d] = b1; break;
    case 592: c.f[d] = a1; c.ps1[d] = b0; break;
    case 624: c.f[d] = a1; c.ps1[d] = b1; break;
    default:
        switch (xo & 31) {
        case 10: ps_set(c, d, a0 + b1, k1); break;
        case 11: ps_set(c, d, k0, a0 + b1); break;
        case 12: ps_set(c, d, a0 * k0, a1 * k0); break;
        case 13: ps_set(c, d, a0 * k1, a1 * k1); break;
        case 14: ps_set(c, d, a0 * k0 + b0, a1 * k0 + b1); break;
        case 15: ps_set(c, d, a0 * k1 + b0, a1 * k1 + b1); break;
        case 18: ps_set(c, d, a0 / b0, a1 / b1); break;
        case 20: ps_set(c, d, a0 - b0, a1 - b1); break;
        case 21: ps_set(c, d, a0 + b0, a1 + b1); break;
        case 23: ps_set(c, d, a0 >= 0.0 ? k0 : b0, a1 >= 0.0 ? k1 : b1); break;
        case 24: ps_set(c, d, 1.0 / b0, 1.0 / b1); break;
        case 25: ps_set(c, d, a0 * k0, a1 * k1); break;
        case 26: ps_set(c, d, 1.0 / std::sqrt(b0), 1.0 / std::sqrt(b1)); break;
        case 28: ps_set(c, d, a0 * k0 - b0, a1 * k1 - b1); break;
        case 29: ps_set(c, d, a0 * k0 + b0, a1 * k1 + b1); break;
        case 30: ps_set(c, d, -(a0 * k0 - b0), -(a1 * k1 - b1)); break;
        case 31: ps_set(c, d, -(a0 * k0 + b0), -(a1 * k1 + b1)); break;
        default: return false;
        }
    }
    if (i.record()) cr1_rc(c);
    return true;
}
} // namespace

bool tls_step(PPCContext& c, uint32_t pc, uint32_t word) {
    const Word i{word};
    const unsigned op = i.op(), a = i.a(), d = i.d();
    const uint32_t imm = i.immediate();
    switch (op) {
    case 3: if (trap_cond(d, c.r[a], imm)) ppc_trap(c, pc); break;
    case 4: return paired(c, i);
    case 7: c.r[d] = c.r[a] * imm; break;
    case 8: c.r[d] = add_ca(c, ~c.r[a], imm, 1); break;
    case 10: cr_cmp_u(c, i.field(), c.r[a], word & 0xffff); break;
    case 11: cr_cmp_s(c, i.field(), int32_t(c.r[a]), int32_t(imm)); break;
    case 12: case 13:
        c.r[d] = add_ca(c, c.r[a], imm, 0);
        if (op == 13) cr0_rc(c, c.r[d]);
        break;
    case 14: c.r[d] = i.base(c) + imm; break;
    case 15: c.r[d] = i.base(c) + (imm << 16); break;
    case 17:
        if (!(word & 2)) return false;
        ppc_syscall(c, pc);
        break;
    case 19: return condition(c, i);
    case 20: case 21: case 23: {
        // PPC bit 0 is the MSB. MB > ME selects the two outer ranges.
        const unsigned mb = i.fc(), me = i.xo() & 31;
        const uint32_t left = ~0u >> mb, right = ~0u << (31 - me);
        const uint32_t mask = mb <= me ? left & right : left | right;
        const uint32_t bits = rotl32(c.r[d], op == 23 ? c.r[i.b()] : i.b());
        c.r[a] = (bits & mask) | (op == 20 ? c.r[a] & ~mask : 0);
        if (i.record()) cr0_rc(c, c.r[a]);
        break;
    }
    case 24: case 25: case 26: case 27: case 28: case 29: {
        const uint32_t bits = op & 1 ? word << 16 : word & 0xffff;
        if (op < 26) c.r[a] = c.r[d] | bits;
        else if (op < 28) c.r[a] = c.r[d] ^ bits;
        else { c.r[a] = c.r[d] & bits; cr0_rc(c, c.r[a]); }
        break;
    }
    case 31: return extended(c, pc, i);
    case 46: case 47: {
        uint32_t ea = i.base(c) + imm;
        for (unsigned k = d; k < 32; ++k, ea += 4) {
            if (op == 46) c.r[k] = ld32(ea);
            else st32(ea, c.r[k]);
        }
        break;
    }
    case 56: case 57: case 60: case 61: {
        const uint32_t displacement = ((word & 4095) ^ 2048u) - 2048u;
        const uint32_t ea = i.base(c) + displacement;
        const int w = (word >> 15) & 1, gqr = (word >> 12) & 7;
        if (op & 4) psq_store(c, d, ea, w, gqr);
        else psq_load(c, d, ea, w, gqr);
        if (op & 1) c.r[a] = ea;
        break;
    }
    case 59: case 63: return floating(c, i);
    default:
        if (op >= 32 && op <= 55) return transfer(c, i, op, i.base(c) + imm);
        return false;
    }
    return true;
}

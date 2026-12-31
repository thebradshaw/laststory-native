// The game's own library loops that load times hang on, done by the host (build 76): filling and copying memory, the
// length of a string and a letter in it, unpacking (LZ77, both kinds) and the small-block allocator's search
// for a free block; and of what runs every frame, the matrix library's two most called. Recompiled, each goes byte by byte or bit by bit; the results are the same.
// TLS_NATIVES=0: the game's own code. TLS_NATIVECHECK=1: both, compared.
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <vector>
#if defined(__SSE2__) || defined(__x86_64__)
#include <emmintrin.h>
#elif defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "ppc.h"
#include "rt.h"
#ifdef TLS_PORTABLE
#include "motion.h"
#include "model_motion.h"
#endif

namespace {
PPCFunc o_fill, o_copy, o_strlen, o_strchr, o_unpack, o_run, o_concat, o_multvec, o_block[2];
// all of [a, a + n) in plain memory (from 0xC0000000 on it is the hardware's)
bool plain(uint32_t a, uint32_t n) { return a >= 0x80000000u && a < 0xC0000000u && n <= 0xC0000000u - a; }

void fill(PPCContext& c) {                               // r3 where, r4 the byte, r5 how many
    if (!plain(c.r[3], c.r[5])) { o_fill(c); return; }
    std::memset(g_mem + c.r[3], (int)(c.r[4] & 0xFF), c.r[5]);
    PPC_POLL(c);
}
void copy(PPCContext& c) {                               // memcpy: r3 to, r4 from, r5 how many (they may overlap)
    if (!plain(c.r[3], c.r[5]) || !plain(c.r[4], c.r[5])) { o_copy(c); return; }
    std::memmove(g_mem + c.r[3], g_mem + c.r[4], c.r[5]);
    PPC_POLL(c);
}
void length(PPCContext& c) {
    if (!plain(c.r[3], 0x10000)) { o_strlen(c); return; }
    c.r[3] = (uint32_t)std::strlen((const char*)g_mem + c.r[3]);
}
void letter(PPCContext& c) {                             // strchr
    if (!plain(c.r[3], 0x10000)) { o_strchr(c); return; }
    const char* s = (const char*)g_mem + c.r[3];
    const char* at = std::strchr(s, (int)(c.r[4] & 0xFF));
    c.r[3] = at ? c.r[3] + (uint32_t)(at - s) : 0;
}

// CXUncompressLZ: r3 the packed data (its first byte 0x1n, the size after it, low byte first), r4 where to
void unpack(PPCContext& c) {
    const uint32_t from = c.r[3], to = c.r[4];
    if (!plain(from, 8) || (ld8(from) & 0xF0) != 0x10) { o_unpack(c); return; }
    const uint8_t* s = g_mem + from;
    const bool longer = s[0] & 0x0F;                     // LZ11: three kinds of length
    uint32_t left = s[1] | s[2] << 8 | (uint32_t)s[3] << 16;
    s += 4;
    if (!left) { left = s[0] | s[1] << 8 | s[2] << 16 | (uint32_t)s[3] << 24; s += 4; }
    if (!plain(to, left)) { o_unpack(c); return; }
    uint8_t* d = g_mem + to;
    while (left) {
        uint32_t flags = *s++;
        for (int i = 0; i < 8 && left; ++i, flags <<= 1) {
            if (!(flags & 0x80)) { *d++ = *s++; --left; continue; }
            uint32_t n = s[0] >> 4;
            if (!longer) n += 3;
            else if (n == 1) { n = ((s[0] & 0x0Fu) << 12 | s[1] << 4 | s[2] >> 4) + 0x111; s += 2; }
            else if (n == 0) { n = ((s[0] & 0x0Fu) << 4 | s[1] >> 4) + 0x11; s += 1; }
            else n += 1;
            const uint32_t back = ((s[0] & 0x0Fu) << 8 | s[1]) + 1;
            s += 2;
            n = std::min(n, left);
            left -= n;
            if (back >= n) std::memcpy(d, d - back, n);
            else if (back == 1) std::memset(d, d[-1], n);
            else for (uint32_t k = 0; k < n; ++k) d[k] = d[(int64_t)k - back];
            d += n;
        }
    }
    PPC_POLL(c);
}

// The small-block allocator: r3 the pool, r4 the size asked for. Pool +8: per class {block size, words of its
// map}, +0xC the classes; from +0x10 per class {its map, its blocks, blocks in use, the most there were}.
// A set bit is a block in use; the first free one from the class's own map on, in the next classes' too.
template <int I> void block(PPCContext& c) {
    const uint32_t pool = c.r[3], classes = ld32(pool + 8), last = ld32(pool + 0xC) - 1;
    if (!plain(pool, 0x20) || !plain(classes, 8)) { o_block[I](c); return; }
    uint32_t k = 0;
    while (ld32(classes + 8 * k) < c.r[4]) ++k;
    uint32_t at = ld32(pool + 0x10 * k + 0x10);
    const uint32_t end = ld32(pool + 0x10 * last + 0x10) + 4 * ld32(classes + 8 * last + 4);
    if (at > end || !plain(at, end - at)) { o_block[I](c); return; }
    for (uint64_t two; end - at >= 8 && (std::memcpy(&two, g_mem + at, 8), two == ~0ull); ) at += 8;
    while (at != end && ld32(at) == ~0u) at += 4;
    if (at == end) { c.r[3] = 0; return; }
    const uint32_t used = ld32(at), bit = (uint32_t)__builtin_ctz(~used);
    st32(at, used | 1u << bit);
    uint32_t word = (at - ld32(pool + 0x10)) / 4;
    for (k = 0; word >= ld32(classes + 8 * k + 4); ++k) word -= ld32(classes + 8 * k + 4);
    const uint32_t its = pool + 0x10 * k, size = ld32(classes + 8 * k), now = ld32(its + 0x18) + 1;
    st32(its + 0x18, now);
    st32(its + 0x1C, (uint32_t)std::max((int32_t)ld32(its + 0x1C), (int32_t)now));
    c.r[3] = ld32(its + 0x14) + word * 32 * size + bit * size;
}

// A table of runs: r3 +2 how many, +4 the runs {length, value}; r4 which entry of what they stand for
void run_find(PPCContext& c) {
    const uint32_t n = ld16(c.r[3] + 2), runs = ld32(c.r[3] + 4), want = c.r[4];
    if (n && !plain(runs, 4 * n)) { o_run(c); return; }
    const uint8_t* p = g_mem + runs;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < n; ++i, p += 4) {
        sum = (sum + (p[0] << 8 | p[1])) & 0xFFFF;
        if (want < sum) { c.r[3] = p[2] << 8 | p[3]; return; }
    }
    c.r[3] = 0;
}

#if defined(__SSE2__) || defined(__x86_64__) || (defined(__aarch64__) && defined(__ARM_NEON))
// The matrix library's two most called (PSMTXConcat: r3 x r4 to r5; PSMTXMultVec: r3 x r4 to r5): two numbers at a
// time as the console has them, each step worked out in doubles and rounded to a float as the recompiled code does.
// Inputs and results are big-endian float pairs. Use unaligned loads and
// stores. All input lanes must be read before an aliased output is written.
#if defined(__SSE2__) || defined(__x86_64__)
using Pair = __m128d;
Pair two(const uint8_t* p) {
    uint32_t u[2];
    std::memcpy(u, p, 8);
    return _mm_cvtps_pd(_mm_castsi128_ps(_mm_set_epi32(0, 0, (int)__builtin_bswap32(u[1]), (int)__builtin_bswap32(u[0]))));
}
__m128d rounded(__m128d v) { return _mm_cvtps_pd(_mm_cvtpd_ps(v)); }
void put_two(uint8_t* p, __m128d v) {
    uint64_t u;
    _mm_storel_epi64((__m128i*)&u, _mm_castps_si128(_mm_cvtpd_ps(v)));
    u = __builtin_bswap64(u);
    u = u >> 32 | u << 32;
    std::memcpy(p, &u, 8);
}
__m128d first(__m128d v) { return _mm_unpacklo_pd(v, v); }
__m128d second(__m128d v) { return _mm_unpackhi_pd(v, v); }
Pair pair_of(double lo, double hi) { return _mm_set_pd(hi, lo); }
Pair mul(Pair a, Pair b) { return _mm_mul_pd(a, b); }
Pair add(Pair a, Pair b) { return _mm_add_pd(a, b); }
double sum(Pair v) { return _mm_cvtsd_f64(v) + _mm_cvtsd_f64(second(v)); }
#else
using Pair = float64x2_t;
Pair two(const uint8_t* p) {
    return vcvt_f64_f32(vreinterpret_f32_u8(vrev32_u8(vld1_u8(p))));
}
Pair rounded(Pair v) { return vcvt_f64_f32(vcvt_f32_f64(v)); }
void put_two(uint8_t* p, Pair v) {
    vst1_u8(p, vrev32_u8(vreinterpret_u8_f32(vcvt_f32_f64(v))));
}
Pair first(Pair v) { return vdupq_laneq_f64(v, 0); }
Pair second(Pair v) { return vdupq_laneq_f64(v, 1); }
Pair pair_of(double lo, double hi) { return {lo, hi}; }
Pair mul(Pair a, Pair b) { return vmulq_f64(a, b); }
Pair add(Pair a, Pair b) { return vaddq_f64(a, b); }
double sum(Pair v) { return vaddvq_f64(v); }
#endif

void concat(PPCContext& c) {
    if (!plain(c.r[3], 48) || !plain(c.r[4], 48) || !plain(c.r[5], 48)) { o_concat(c); return; }
    const uint8_t *a = g_mem + c.r[3], *b = g_mem + c.r[4];
    uint8_t* d = g_mem + c.r[5];
    Pair l[3], r[3], al[3], ar[3];
    for (int i = 0; i < 3; ++i) { l[i] = two(b + 16 * i); r[i] = two(b + 16 * i + 8); al[i] = two(a + 16 * i); ar[i] = two(a + 16 * i + 8); }
    const Pair unit = pair_of(0.0, 1.0);
    for (int i = 0; i < 3; ++i) {
        Pair x = first(al[i]), y = second(al[i]), z = first(ar[i]), w = second(ar[i]);
        Pair left = rounded(mul(l[0], x)), right = rounded(mul(r[0], x));
        left = rounded(add(mul(l[1], y), left));
        right = rounded(add(mul(r[1], y), right));
        left = rounded(add(mul(l[2], z), left));
        right = rounded(add(mul(r[2], z), right));
        right = add(mul(unit, w), right);
        put_two(d + 16 * i, left);
        put_two(d + 16 * i + 8, right);
    }
}
void mult_vec(PPCContext& c) {
#ifdef TLS_PORTABLE
    // During culling r26 identifies the instance. The input to MultVec
    // can be a bounding volume on a bone, so don't take its translation.
    if (c.lr == 0x8008EC7C && tls_refine_motion)
        tls_model::remember(c.r[26], c.r[30], [](uint32_t p) { return ld32(p); });
#endif
    if (!plain(c.r[3], 48) || !plain(c.r[4], 12) || !plain(c.r[5], 12)) { o_multvec(c); return; }
    const uint8_t *m = g_mem + c.r[3], *v = g_mem + c.r[4];
    const Pair xy = two(v), z1 = pair_of(std::bit_cast<float>(ld32(c.r[4] + 8)), 1.0);
    uint32_t out[3];
    for (int i = 0; i < 3; ++i) {
        const Pair s = rounded(add(mul(two(m + 16 * i + 8), z1), rounded(mul(two(m + 16 * i), xy))));
        out[i] = std::bit_cast<uint32_t>((float)sum(s));
    }
    for (int i = 0; i < 3; ++i) st32(c.r[5] + 4 * i, out[i]);
}
#else
void concat(PPCContext& c) { o_concat(c); }
void mult_vec(PPCContext& c) { o_multvec(c); }
#endif

// TLS_NATIVECHECK: the native one, everything put back, the game's own, and what each left compared
struct Checked { const char* what; PPCFunc own, *game; uint32_t runs = 0, bad = 0; };
Checked checked[] = {{"fill", fill, &o_fill}, {"strlen", length, &o_strlen}, {"strchr", letter, &o_strchr},
                     {"unpack", unpack, &o_unpack}, {"block", block<0>, &o_block[0]}, {"block 2", block<1>, &o_block[1]},
                     {"copy", copy, &o_copy}, {"run", run_find, &o_run}, {"concat", concat, &o_concat}, {"vector", mult_vec, &o_multvec}};
template <int I> void both(PPCContext& c) {
    Checked& k = checked[I];
    const PPCContext was = c;
    std::vector<std::pair<uint32_t, uint32_t>> parts;    // the memory it may write
    if (I == 0 || I == 6) parts = {{c.r[3], c.r[5]}};
    if (I == 8 || I == 9) parts = {{c.r[5], I == 8 ? 48u : 12u}};
    if (I == 3) {
        const uint8_t* s = g_mem + c.r[3];
        uint32_t n = s[1] | s[2] << 8 | (uint32_t)s[3] << 16;
        if (!n) n = s[4] | s[5] << 8 | s[6] << 16 | (uint32_t)s[7] << 24;
        parts = {{c.r[4], n + 16}};
    }
    if (I == 4 || I == 5) {
        const uint32_t classes = ld32(c.r[3] + 8), n = ld32(c.r[3] + 0xC), map = ld32(c.r[3] + 0x10);
        parts = {{c.r[3], 0x10 + 0x10 * n}, {map, ld32(c.r[3] + 0x10 * n) + 4 * ld32(classes + 8 * n - 4) - map}};
    }
    auto read = [&] { std::vector<uint8_t> v; for (auto [a, n] : parts) v.insert(v.end(), g_mem + a, g_mem + a + n); return v; };
    const auto before = read();
    k.own(c);
    const auto mine = read();
    const uint32_t r3 = c.r[3];
    size_t at = 0;
    for (auto [a, n] : parts) { std::memcpy(g_mem + a, before.data() + at, n); at += n; }
    c = was;
    (*k.game)(c);
    ++k.runs;
    if (mine != read() || (I != 0 && I != 3 && I != 8 && I != 9 && r3 != c.r[3])) ++k.bad, rt_log("natives: %s differs (r3 %08X, r4 %08X, r5 %08X)", k.what, was.r[3], was.r[4], was.r[5]);
    if (!(k.runs & (k.runs - 1))) rt_log("natives: %s compared %u times, %u differ", k.what, k.runs, k.bad);
}

RtGameLayer layer("natives", [] {
    const char* e = std::getenv("TLS_NATIVES");
    if (e && *e == '0') return;
    const bool check = std::getenv("TLS_NATIVECHECK") != nullptr;
    o_fill = ppc_hook("Fill_Memory", check ? both<0> : fill);
    o_copy = ppc_hook("memcpy", check ? both<6> : copy);
    o_run = ppc_hook("Run_Find", check ? both<7> : run_find);
    o_concat = ppc_hook("PSMTXConcat", check ? both<8> : concat);
    o_multvec = ppc_hook("PSMTXMultVec", check ? both<9> : mult_vec);
    o_strlen = ppc_hook("strlen", check ? both<1> : length);
    o_strchr = ppc_hook("Find_Letter", check ? both<2> : letter);
    o_unpack = ppc_hook("CXUncompress", check ? both<3> : unpack);
    o_block[0] = ppc_hook("Block_Take", check ? both<4> : block<0>);
    o_block[1] = ppc_hook("Block_Take2", check ? both<5> : block<1>);
});
}  // namespace

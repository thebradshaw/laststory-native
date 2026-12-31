// A small ARM64 translator for hot Gekko instructions. Compile only local,
// straight-line operations. OS calls, IO, hooks, complex branches and all
// unrecognised instructions stay in the portable dispatcher. Translated
// functions never call other functions or keep state across guest polls.
#include "arm64.h"
#include "ppc.h"
#include <atomic>
#include <algorithm>
#ifdef __aarch64__
#include <cstddef>
#include <cstring>
#include <memory>
#include <sys/mman.h>
#include <unistd.h>

namespace {
constexpr unsigned maxWords = 32;
constexpr unsigned capacity = 48u << 20;
constexpr unsigned mirrorLimit = 12u << 20;
constexpr unsigned mem1 = 0x80000000, size1 = 24u << 20;
constexpr unsigned mem2 = 0x90000000, size2 = 64u << 20;
constexpr unsigned so = offsetof(PPCContext, xer_so);
constexpr unsigned cr = offsetof(PPCContext, cr);
constexpr unsigned ctr = offsetof(PPCContext, ctr);
constexpr unsigned lr = offsetof(PPCContext, lr);
constexpr unsigned ret = 0xd65f03c0;
constexpr unsigned bti = 0xd503245f;

// Leaf ABI: x0=context, x1=RAM base, w2=guest PC, x3=pending IRQ.
// w4=effective address, w5..8=temporaries, w9=memory limit.
// No host stack access, branches outside the block or indirect jumps.
// Each guard exits BEFORE the operation that needs the interpreter.
struct Emitter {
    uint32_t code[1024];
    struct Exit { unsigned at, word; } exits[maxWords * 3];
    unsigned n = 0, guards = 0, word = 0;
    void emit(uint32_t op) { code[n++] = op; }
    void guard(uint32_t branch) {
        exits[guards++] = {n, word};
        emit(branch);
    }
    void finish(unsigned end) {
        exit_at(end);
        unsigned last = ~0u, label = 0;
        for (unsigned i = 0; i < guards; ++i) {
            auto [at, w] = exits[i];
            if (last != w) { last = w; label = n; exit_at(w); }
            code[at] |= (label - at) << 5;
        }
    }
    void exit_at(unsigned w) {
        emit(0x11000040 | (w * 4 << 10));  // add w0,w2,#bytes
        emit(ret);
    }
    void imm(unsigned r, uint32_t value) {
        if ((value >> 16) == 0xffff) emit(0x12800000 | ((~value & 65535) << 5) | r);
        else if (!(value & 65535)) emit(0x52a00000 | ((value >> 16) << 5) | r);
        else {
            emit(0x52800000 | ((value & 65535) << 5) | r);
            if (value >> 16) emit(0x72a00000 | ((value >> 16) << 5) | r);
        }
    }
    void load(unsigned reg, unsigned offset) { emit(0xb9400000 | (offset << 8) | reg); }
    void store(unsigned reg, unsigned offset) { emit(0xb9000000 | (offset << 8) | reg); }
    void get(unsigned reg, unsigned a) { load(reg, a * 4); }
    void put(unsigned reg, unsigned a) { store(reg, a * 4); }
    void ldf(unsigned reg, unsigned a, bool high = false) {
        const auto off = high ? offsetof(PPCContext, ps1) : offsetof(PPCContext, f);
        emit(0xfd400000 | (((off >> 3) + a) << 10) | reg);
    }
    void stf(unsigned reg, unsigned d, bool high = false) {
        const auto off = high ? offsetof(PPCContext, ps1) : offsetof(PPCContext, f);
        emit(0xfd000000 | (((off >> 3) + d) << 10) | reg);
    }
    void compare(unsigned field, bool sign) {
        // NZCV from a comparison. STRB and CSET preserve flags.
        unsigned offset = cr + 4 * field;
        emit(sign ? 0x1a9fa7e7 : 0x1a9f27e7); // LT/LO
        emit(0x39000007 | ((offset + 0) << 10));
        emit(sign ? 0x1a9fd7e7 : 0x1a9f97e7); // GT/HI
        emit(0x39000007 | ((offset + 1) << 10));
        emit(0x1a9f17e7);                       // EQ
        emit(0x39000007 | ((offset + 2) << 10));
        emit(0x39400007 | (so << 10));
        emit(0x39000007 | ((offset + 3) << 10));
    }
    void record7() { emit(0x710000ff); compare(0, true); } // cmp w7,#0
    void add_imm(unsigned dst, unsigned a, uint32_t v) {
        if (!a) { imm(dst, v); return; }
        get(dst, a);
        if (!v) return;
        bool sub = v > 0x7fffffff;
        uint32_t magnitude = sub ? 0u - v : v;
        if (magnitude < 4096)
            emit((sub ? 0x51000000 : 0x11000000) | (magnitude << 10) | dst << 5 | dst);
        else {
            imm(8, v);
            emit(0x0b080000 | dst << 5 | dst);
        }
    }

    // Ranges crossing the I/O boundary use WiiKit's helpers. Stores that
    // might alter this block also return immediately for a fresh decode.
    void address_check(bool writing) {
        emit(0x6b09009f);                          // cmp w4,w9
        guard(0x54000002);                         // b.hs
        if (writing) {
            emit(0x4b020085);                      // sub w5,w4,w2
            emit(0x11001ca5);                      // add w5,w5,#7
            emit(0x710000bf | (maxWords * 4 + 7) << 10);
            guard(0x54000003);                     // b.lo
        }
    }

    bool memory(unsigned op, uint32_t w, bool indexed) {
        unsigned d = w >> 21 & 31, a = w >> 16 & 31, b = w >> 11 & 31;
        bool pair = op == 56 || op == 57 || op == 60 || op == 61;
        bool update = op & 1;
        op &= ~1u;
        bool write = op == 36 || op == 38 || op == 44 || op == 52 || op == 54 || op == 60;
        if (indexed) {
            get(4, b);
            if (a) { get(5, a); emit(0x0b050084); }
        } else {
            uint32_t offset = pair ? ((w & 4095) ^ 2048u) - 2048 : uint32_t(int16_t(w));
            add_imm(4, a, offset);
        }
        address_check(write);
        if (pair) {
            // Quantised data needs the slow path. GQRs can change at runtime.
            load(5, offsetof(PPCContext, gqr) + ((w >> 12) & 7) * 4);
            guard(0x37000005 | ((write ? 2u : 18u) << 19)); // tbnz w5,#bit
        }
        switch (op) {
        case 32: emit(0xb8644826); emit(0x5ac008c6); put(6, d); break;
        case 34: emit(0x38644826); put(6, d); break;
        case 36: get(6, d); emit(0x5ac008c6); emit(0xb8244826); break;
        case 38: get(6, d); emit(0x38244826); break;
        case 40: case 42:
            emit(0x78644826); emit(0x5ac004c6);
            if (op == 42) emit(0x13003cc6);
            put(6, d); break;
        case 44: get(6, d); emit(0x5ac004c6); emit(0x78244826); break;
        case 48: case 56: {
            bool two = pair && !(w & 0x8000);
            emit(two ? 0xf8644826 : 0xb8644826);
            emit(0x5ac008c7);                       // rev w7,w6
            emit(0x1e2700e0); emit(0x1e22c000);     // fmov s0,w7; fcvt d0,s0
            stf(0, d);
            if (two) {
                emit(0xd360fcc6); emit(0x5ac008c6);
                emit(0x1e2700c0); emit(0x1e22c000);
            } else if (pair) emit(0x1e6e1000);
            stf(0, d, true);
            break;
        }
        case 50: emit(0xf8644826); emit(0xdac00cc6); emit(0x9e6700c0); stf(0, d); break;
        case 52: case 60:
            ldf(0, d); emit(0x1e624000); emit(0x1e260006); emit(0x5ac008c6);
            if (pair && !(w & 0x8000)) {
                ldf(0, d, true); emit(0x1e624000); emit(0x1e260007); emit(0x5ac008e7);
                emit(0xaa0780c6); emit(0xf8244826);
            } else emit(0xb8244826);
            break;
        case 54: ldf(0, d); emit(0x9e660006); emit(0xdac00cc6); emit(0xf8244826); break;
        default: return false;
        }
        if (update) put(4, a);
        return true;
    }

    bool floating(unsigned op, uint32_t w) {
        if (w & 1) return false; // FPSCR record forms
        unsigned d = w >> 21 & 31, a = w >> 16 & 31, b = w >> 11 & 31, k = w >> 6 & 31;
        unsigned xo = w >> 1 & 1023;
        bool pair = op == 4, single = op == 59;
        if (pair && ((xo & 30) == 6 || xo == 1014)) return false;
        for (unsigned lane = 0; lane <= unsigned(pair); ++lane) {
            // Snapshot/delay both results when the inputs alias a destination.
            bool round = single || pair;
            if (xo == 40 || xo == 72 || xo == 136 || xo == 264 || (!pair && xo == 12)) {
                if (single) return false;
                ldf(0, b, lane);
                if (xo == 136 || xo == 264) emit(0x1e60c000);
                if (xo == 40 || xo == 136) emit(0x1e614000);
                round = xo == 12;
            } else if (pair && (xo == 528 || xo == 560 || xo == 592 || xo == 624)) {
                ldf(0, lane ? b : a, lane ? (xo & 32) : (xo & 64));
                round = false;
            } else {
                unsigned type = xo & 31;
                if (!pair && !(type & 16)) return false;
                if (type == 18 || type == 20 || type == 21) {
                    ldf(0, a, lane); ldf(1, b, lane);
                    emit(type == 18 ? 0x1e611800 : type == 20 ? 0x1e613800 : 0x1e612800);
                } else if (type == 25 || type >= 28 || (pair && type >= 12 && type <= 15)) {
                    ldf(0, a, lane); ldf(2, k, type < 16 ? (type & 1) : lane);
                    emit(0x1e620800);
                    if (type >= 28 || type == 14 || type == 15) {
                        ldf(1, b, lane);
                        emit(type & 1 || type < 16 ? 0x1e612800 : 0x1e613800);
                        if (type >= 30) emit(0x1e614000);
                    }
                } else if (!pair && type == 22) {
                    ldf(1, b); emit(0x1e61c020);
                } else if (!single && type == 23) {
                    ldf(0, a, lane); ldf(1, b, lane); ldf(2, k, lane);
                    emit(0x1e602008); emit(0x1e61ac40);
                } else return false;
            }
            if (round) { emit(0x1e624000); emit(0x1e22c000); }
            if (pair && lane == 0) emit(0x1e604003); // fmov d3,d0
            else {
                stf(pair ? 3 : 0, d);
                if (pair || round) stf(0, d, true);
            }
        }
        return true;
    }

    bool instruction(uint32_t w) {
        unsigned op = w >> 26, d = w >> 21 & 31, a = w >> 16 & 31, b = w >> 11 & 31;
        unsigned xo = w >> 1 & 1023;
        if (w == 0x60000000) return true;
        if (op == 31 && (xo & 31) == 23 && xo <= 759) return memory(32 + (xo >> 5), w, true);
        if (op == 4 || op == 59 || op == 63) return floating(op, w);
        if (op >= 32 && op <= 61) return memory(op, w, false);
        if (op == 14 || op == 15) {
            add_imm(7, a, op == 14 ? uint32_t(int16_t(w)) : w << 16);
            put(7, d);
        } else if (op == 7) {
            get(5, a); imm(6, int16_t(w)); emit(0x1b067ca7); put(7, d);
        } else if (op == 10 || op == 11 || (op == 31 && (xo == 0 || xo == 32))) {
            get(5, a);
            if (op == 31) get(6, b);
            else imm(6, op == 10 ? w & 65535 : uint32_t(int16_t(w)));
            emit(0x6b0600bf);
            compare(d >> 2, op == 11 || (op == 31 && xo == 0));
        } else if (op >= 24 && op <= 29) {
            get(5, d); imm(6, op & 1 ? w << 16 : w & 65535);
            emit(op < 26 ? 0x2a0600a7 : op < 28 ? 0x4a0600a7 : 0x0a0600a7);
            put(7, a);
            if (op >= 28) record7();
        } else if (op == 20 || op == 21) {
            unsigned mb = w >> 6 & 31, me = xo & 31;
            unsigned left = ~0u >> mb, right = ~0u << (31 - me);
            unsigned mask = mb <= me ? left & right : left | right;
            get(5, d);
            emit(0x138500a7 | (((32-b)&31) << 10)); // ror w7,w5,#(32-shift)
            if (mask != ~0u) {
                imm(6, mask);
                emit(0x0a0600e7);
                if (op == 20) {
                    get(5, a);
                    emit(0x0a2600a5);
                    emit(0x2a0500e7);
                }
            }
            put(7, a);
            if (w & 1) record7();
        } else if (op == 31) {
            if (xo == 339 || xo == 467) {
                unsigned spr = a | b << 5;
                if (spr != 8 && spr != 9) return false;
                if (xo == 339) { load(7, spr == 8 ? lr : ctr); put(7, d); }
                else { get(7, d); store(7, spr == 8 ? lr : ctr); }
                return true;
            }
            if (xo == 266 || xo == 40 || xo == 235 || xo == 104) {
                get(5, a); get(6, b);
                emit(xo == 266 ? 0x0b0600a7 : xo == 40 ? 0x4b0500c7 :
                     xo == 235 ? 0x1b067ca7 : 0x4b0503e7);
                put(7, d);
            } else {
                get(5, d);
                if (xo != 26 && xo != 922 && xo != 954) get(6, b);
                switch (xo) {
                case 26: emit(0x5ac010a7); break;
                case 28: emit(0x0a0600a7); break;
                case 60: emit(0x0a2600a7); break;
                case 124: emit(0x2a0600a7); emit(0x2a2703e7); break;
                case 284: emit(0x4a2600a7); break;
                case 316: emit(0x4a0600a7); break;
                case 412: emit(0x2a2600a7); break;
                case 444: emit(0x2a0600a7); break;
                case 476: emit(0x0a0600a7); emit(0x2a2703e7); break;
                case 922: emit(0x13003ca7); break;
                case 954: emit(0x13001ca7); break;
                default: return false;
                }
                put(7, a);
            }
            if (w & 1) record7();
        } else return false;
        return true;
    }

    unsigned build(uint32_t pc, unsigned limit) {
        emit(bti);
        imm(9, 0xbffffff8u);
        const unsigned begin = n;
        for (; word < limit && n < 800; ++word) {
            const unsigned w = ld32(pc + 4 * word);
            // A counted loop entirely contained in this block. Preserve
            // the interrupt poll at every back-edge. If pending, let the
            // portable dispatcher handle the branch (including CTR) once.
            if (word >= 3 && w == (0x42000000u | (uint16_t)(-4 * int(word)))) {
                emit(0xb9400067); guard(0x35000007); // ldr w7,[x3]; cbnz
                load(7, ctr); emit(0x510004e7); store(7, ctr);
                emit(0x35000007 | (((begin - n) & 0x7ffff) << 5));
                ++word;
                break;
            }
            unsigned before = n, saved = guards;
            if (!instruction(w)) { n = before; guards = saved; break; }
        }
        finish(word);
        return word;
    }
};

// Use a sparse table, populated only for executed guest pages. Snapshots
// are stored as ordinary read/write data, separately from the code pool.
// A new RSO, patched branch or overwritten function must never see stale code.
struct Slot {
    uint32_t at, snapshot;
    uint8_t hits, bytes;
};
struct Page { Slot entry[1024]; };
struct Cache {
    std::unique_ptr<Page> pages[(size1 + size2) >> 12];
    uint8_t* code = nullptr;
    std::unique_ptr<uint8_t[]> saved;
    unsigned used = 0, sealed = 0, snapshots = 0, pageSize = 0, pending = 0;
    bool full = false;
    ~Cache() { if (code) munmap(code, capacity); }

    // Publish a batch once. No page is ever executable and writable at
    // the same time, and published instructions are never modified.
    bool publish() {
        unsigned end = (used + pageSize - 1) & ~(pageSize - 1);
        if (end <= sealed || end > capacity) return false;
        __builtin___clear_cache(reinterpret_cast<char*>(code + sealed), reinterpret_cast<char*>(code + used));
        if (mprotect(code + sealed, end - sealed, PROT_READ | PROT_EXEC)) {
            full = true;
            return false;
        }
        used = sealed = end;
        pending = 0;
        return true;
    }
    bool init() {
        long page = sysconf(_SC_PAGESIZE);
        if (page < 4096 || page > 65536 || (page & (page - 1))) return false;
        pageSize = unsigned(page);
        saved.reset(new (std::nothrow) uint8_t[mirrorLimit]);
        if (!saved) return false;
        void* region = mmap(nullptr, capacity, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
        if (region == MAP_FAILED) return false;
        code = static_cast<uint8_t*>(region);
        // Detect devices on which making a code cache executable is disallowed.
        uint32_t probe[] = {bti, ret};
        std::memcpy(code, probe, sizeof probe);
        used = sizeof probe;
        return publish();
    }

    void compile(Slot& slot, uint32_t pc, unsigned words);
};
std::unique_ptr<Cache> cache;
std::atomic<uint64_t> compiled{0};

void Cache::compile(Slot& slot, uint32_t pc, unsigned words) {
    Emitter emitter;
    unsigned count = emitter.build(pc, words);
    slot.hits = 255;
    if (count < 3) return;
    unsigned length = emitter.n * 4;
    if (used + length > capacity || snapshots + 4*count > mirrorLimit) { full = true; return; }
    std::memcpy(code + used, emitter.code, length);
    std::memcpy(saved.get() + snapshots, g_mem + pc, count * 4);
    slot.at = used;
    slot.snapshot = snapshots;
    slot.bytes = uint8_t(4 * count);
    used += length;
    snapshots += 4 * count;
    if (used - sealed >= pageSize) publish();
    compiled.fetch_add(1, std::memory_order_relaxed);
}
} // namespace

bool tls_arm64_start(bool enable) {
    cache.reset();
    compiled.store(0, std::memory_order_relaxed);
    if (!enable) return false;
    std::unique_ptr<Cache> candidate(new (std::nothrow) Cache{});
    if (!candidate || !candidate->init()) return false;
    cache = std::move(candidate);
    return true;
}

uint64_t tls_arm64_blocks() { return compiled.load(std::memory_order_relaxed); }

uint32_t tls_arm64_run(PPCContext& c, uint32_t pc) {
    Cache* state = cache.get();
    if (!state || (pc & 3)) return pc;
    unsigned offset = pc - mem1;
    if (offset >= size1) {
        if (pc - mem2 >= size2) return pc;
        offset = size1 + (pc - mem2);
    }
    auto& page = state->pages[offset >> 12];
    if (PPC_UNLIKELY(!page)) {
        if (state->full) return pc;
        page.reset(new (std::nothrow) Page{});
        if (!page) { state->full = true; return pc; }
    }
    Slot& slot = page->entry[(offset >> 2) & 1023];
    if (!slot.bytes) {
        if (slot.hits < 8 && ++slot.hits == 8 && !state->full) {
            unsigned bytes = (offset < size1 ? size1 : size1 + size2) - offset;
            state->compile(slot, pc, std::min(maxWords, bytes / 4));
        }
        return pc;
    }
    if (PPC_UNLIKELY(slot.at >= state->sealed)) {
        if (state->full || ++state->pending < 24 || !state->publish()) return pc;
    }
    if (PPC_UNLIKELY(std::memcmp(g_mem + pc, state->saved.get() + slot.snapshot, slot.bytes))) {
        slot = {};
        return pc;
    }
    using Fn = uint32_t (*)(PPCContext*, uint8_t*, uint32_t, std::atomic<uint32_t>*);
    return reinterpret_cast<Fn>(state->code + slot.at)(&c, g_mem, pc, &g_ppc_pending);
}
#else
bool tls_arm64_start(bool) { return false; }
uint32_t tls_arm64_run(PPCContext&, uint32_t pc) { return pc; }
uint64_t tls_arm64_blocks() { return 0; }
#endif

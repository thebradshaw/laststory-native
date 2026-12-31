// Execute guest instructions directly from WiiKit's MEM1 and MEM2. Only
// native hooks re-enter the host. No guest executable bytes are in the APK,
// and no user-supplied file is loaded as Android machine code.
#include "portable.h"
#include "arm64.h"
#include "step.h"
#include "rt.h"
#include <array>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

bool tls_portable = false;

namespace {
std::unordered_map<std::string, uint32_t> symbols;
bool accelerate = false;
constexpr size_t limit = 256;
constexpr uint32_t mem1 = 0x80000000u, size1 = 0x01800000u;
constexpr uint32_t mem2 = 0x90000000u, size2 = 0x04000000u;

// Hooked SDK functions live in MEM1. Most pages have no overrides.
// The table is immutable once os_start_main has started the CPU.
struct Slot {
    uint32_t address;
    PPCFunc replacement;
};
using Page = std::array<Slot*, 1024>;
std::array<std::unique_ptr<Page>, size1 / 4096> hooks;
std::array<Slot, limit> slots;
size_t slot_count;

inline Slot* lookup(uint32_t address) {
    const uint32_t offset = address - mem1;
    if (offset >= size1) return nullptr;
    const auto& page = hooks[offset >> 12];
    return page ? (*page)[(offset >> 2) & 1023] : nullptr;
}

inline bool valid_pc(uint32_t pc) {
    return !(pc & 3u) && ((pc - mem1) < size1 || (pc - mem2) < size2);
}

// Match WiiKit's idle detection for short loops that only inspect small
// data. Waiting is unsafe for counted loops or reads from hardware.
bool idle(uint32_t target, uint32_t pc) {
    bool loaded = false;
    for (auto p = target; p < pc; p += 4) {
        const auto w = ld32(p);
        const auto op = w >> 26, a = w >> 16 & 31, xo = w >> 1 & 1023;
        if (op == 32 || op == 34 || op == 40 || op == 42) {
            if (a != 2 && a != 13) return false;
            loaded = true;
        } else if (op != 10 && op != 11 && op != 21 && w != 0x60000000u &&
                   !(op == 31 && (xo == 0 || xo == 32))) {
            return false;
        }
    }
    return loaded;
}

inline bool taken(PPCContext& c, uint32_t w) {
    const unsigned bo = (w >> 21) & 31, bi = (w >> 16) & 31;
    if (!(bo & 4) && ((--c.ctr == 0) != bool(bo & 2))) return false;
    return (bo & 16) || (bool(c.cr[bi]) == bool(bo & 8));
}

// Short instructions in function prologues and epilogues frequently
// occur in pairs between branches. A block lookup or full decoder call
// per instruction costs more than simply executing them here.
inline bool quick(PPCContext& c, uint32_t w) {
    unsigned dst = w >> 21 & 31, a = w >> 16 & 31, b = w >> 11 & 31;
    unsigned base = a ? c.r[a] : 0;
    uint32_t ea = base + uint32_t(int16_t(w));
    switch (w >> 26) {
        case 14: c.r[dst] = ea; break;
        case 15: c.r[dst] = base + (w << 16); break;
        case 28: c.r[a] = c.r[dst] & (w & 0xffffu); cr0_rc(c, c.r[a]); break;
        case 32: c.r[dst] = ld32(ea); break;
        case 34: c.r[dst] = ld8(ea); break;
        case 36: st32(ea, c.r[dst]); break;
        case 37: st32(ea, c.r[dst]); c.r[a] = ea; break;
        case 31:
            switch (w & 2047) {
                case 23 * 2: c.r[dst] = ld32(base + c.r[b]); break;
                case 444 * 2: c.r[a] = c.r[dst] | c.r[b]; break;
                case 266 * 2: c.r[dst] = c.r[a] + c.r[b]; break;
                case 339 * 2:
                    if (a != 8 || b) return false;
                    c.r[dst] = c.lr;
                    break;
                case 467 * 2:
                    if (a != 8 || b) return false;
                    c.lr = c.r[dst];
                    break;
                default: return false;
            }
            break;
        default: return false;
    }
    return true;
}

template<bool fast>
void dispatch(PPCContext& c, uint32_t pc) {
    // The recompiler treats bclr as a return to its native caller. Mirror
    // this convention even for SDK contexts that don't restore a real LR.
    // Keep ordinary guest calls off the host stack.
    // Most calls, including short native trampolines, never allocate.
    std::array<uint32_t, 64> local;
    unsigned depth = 0;
    std::vector<uint32_t> spill;
    auto pop = [&]() {
        if (--depth < local.size()) return local[depth];
        uint32_t target = spill.back();
        spill.pop_back();
        return target;
    };
    bool at_entry = true;
    for (;;) {
        if (PPC_UNLIKELY(!valid_pc(pc)))
            rt_die("PPC: invalid instruction address %08X, LR %08X", pc, c.lr);
        // Try a translation only at the start of a block. If the block is
        // cold, interpret through its next transfer of control. On a hot
        // exit, execute the first unsupported instruction exactly once.
        uint32_t w = ld32(pc);
        bool translated = false;
        if constexpr (fast) {
            // A branch in the first three words precludes translation.
            // Never speculate across a guest page boundary.
            if (at_entry && (w >> 28) != 4 && (pc & 4095) <= 4084 &&
                    (ld32(pc + 4) >> 28) != 4 && (ld32(pc + 8) >> 28) != 4) {
                const auto after = tls_arm64_run(c, pc);
                translated = after != pc;
                pc = after;
                if (PPC_UNLIKELY(!valid_pc(pc))) rt_die("PPC: block left guest RAM at %08X", pc);
                w = ld32(pc);
            }
        }
        at_entry = true;
        const uint32_t op = w >> 26, xo = (w >> 1) & 1023;
        const bool reg = op == 19 && (xo == 16 || xo == 528);
        if (op != 16 && op != 18 && !reg) {
            if (op == 19 && xo == 50) {  // rfi
                pc = c.spr[26] & ~3u;
                ppc_mtmsr(c, c.spr[27]);
                continue;
            }
            if (PPC_UNLIKELY(!(fast && quick(c, w)) && !tls_step(c, pc, w)))
                rt_die("PPC: unhandled instruction %08X at %08X, LR %08X", w, pc, c.lr);
            pc += 4;
            at_entry = translated;
            continue;
        }
        const uint32_t next = pc + 4;
        const bool link = w & 1;
        if (op != 18 && !taken(c, w)) {
            if (link) c.lr = next;
            pc = next;
            continue;
        }
        if (reg && xo == 16 && !link) {
            if (!depth) return;
            pc = pop();
            continue;
        }
        uint32_t target;
        if (reg) {
            target = (xo == 16 ? c.lr : c.ctr) & ~3u;
        } else {
            const uint32_t sign = op == 18 ? 0x02000000u : 0x8000u;
            const uint32_t delta = ((w & (sign * 2 - 4)) ^ sign) - sign;
            target = ((w & 2u) ? 0u : pc) + delta;
        }
        if (link) {
            c.lr = next;
            // bcl +4 is also used for reading the PC.
            if (target == next) { pc = next; continue; }
        } else if (target <= pc) {
            if (op == 16 && (w & (4u << 21)) && pc - target <= 28 && idle(target, pc))
                PPC_IDLE(c);
            else PPC_POLL(c);
        }
        if (const auto* hook = lookup(target); hook && hook->replacement) {
            hook->replacement(c);
            if (link) pc = next;
            else {
                if (!depth) return;
                pc = pop();
            }
            continue;
        }
        if (link) {
            if (PPC_UNLIKELY(depth >= 16384))
                rt_die("PPC: call depth exceeded at %08X", pc);
            if (depth < local.size()) local[depth] = next;
            else spill.push_back(next);
            ++depth;
        }
        pc = target;
    }
}

void execute(PPCContext& c, uint32_t pc) {
#ifdef __aarch64__
    if (accelerate) return dispatch<true>(c, pc);
#endif
    dispatch<false>(c, pc);
}

// ppc_hook must return a callable original for every intercepted address.
// Each trampoline bypasses its entry hook once. Nested calls still use it.
template<size_t... I>
constexpr auto originals(std::index_sequence<I...>) {
    return std::array<PPCFunc, sizeof...(I)>{
        +[](PPCContext& c) { execute(c, slots[I].address); }...
    };
}
constexpr auto original = originals(std::make_index_sequence<limit>{});
}  // namespace

bool tls_accelerate(bool enabled) {
    accelerate = tls_arm64_start(enabled);
    return accelerate;
}

void tls_prepare(std::unordered_map<std::string, uint32_t> addresses) {
    if (accelerate) tls_accelerate(false);
    symbols = std::move(addresses);
    for (auto& page : hooks) page.reset();
    slot_count = 0;
    tls_portable = true;
    rt_log("PPC: loaded %zu runtime symbols", symbols.size());
}

uint32_t tls_symbol(const char* name) {
    auto it = symbols.find(name);
    return it == symbols.end() ? 0 : it->second;
}

PPCFunc tls_hook(const char* name, PPCFunc replacement) {
    const uint32_t addr = tls_symbol(name);
    if (addr - mem1 >= size1 || (addr & 3u)) {
        rt_log("PPC: no native replacement for %s", name);
        return nullptr;
    }
    auto& page = hooks[(addr - mem1) >> 12];
    if (!page) page = std::make_unique<Page>();
    auto& slot = (*page)[(addr >> 2) & 1023];
    if (!slot) {
        if (slot_count == slots.size()) throw std::runtime_error("PPC hook table full");
        slot = &slots[slot_count++];
        slot->address = addr;
    }
    slot->replacement = replacement;
    return original[slot - slots.data()];
}

void tls_call(PPCContext& c, uint32_t address) {
    if (PPC_UNLIKELY(!valid_pc(address)))
        rt_die("PPC: invalid call target %08X, LR %08X", address, c.lr);
    if (const auto* hook = lookup(address); hook && hook->replacement) hook->replacement(c);
    else execute(c, address);
}

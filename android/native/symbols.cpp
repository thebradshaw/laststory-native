// The on-device subset of tools/names.py. No desktop build, Python runtime
// or signature database is needed. Unknown or ambiguous names stay in PPC.
#include "symbols.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {
using Symbols = std::unordered_map<std::string, uint32_t>;
struct Hook { const char* name; uint32_t address; bool bind = true; };
constexpr Hook hooks[] = {
#include "symbols.inc"
};

std::string read_file(const std::filesystem::path& path, size_t minimum, size_t maximum) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const size_t n = static_cast<size_t>(file.tellg());
    if (!file || n < minimum || n > maximum)
        throw std::runtime_error("Missing or invalid " + path.filename().string());
    std::string bytes(n, '\0');
    if (!file.seekg(0).read(bytes.data(), n))
        throw std::runtime_error("Short read of " + path.filename().string());
    return bytes;
}

// Callers first bound the entire table or section containing the word.
uint32_t be32(std::string_view bytes, size_t offset) {
    const auto* p = reinterpret_cast<const uint8_t*>(bytes.data() + offset);
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

struct Section {
    uint32_t base;
    std::string_view bytes;
    bool contains(uint32_t addr) const { return addr >= base && addr - base < bytes.size(); }
};

struct Image {
    std::vector<Section> code, data;
    explicit Image(std::string_view dol) {
        for (size_t i = 0; i < 18; ++i) {
            const auto off = be32(dol, 4 * i), base = be32(dol, 0x48 + 4 * i), size = be32(dol, 0x90 + 4 * i);
            if (!size) continue;
            const uint64_t end = uint64_t(base) + size;
            if (off < 0x100 || uint64_t(off) + size > dol.size() ||
                !((base >= 0x80000000 && end <= 0x81800000) || (base >= 0x90000000 && end <= 0x94000000)) ||
                (i < 7 && ((base | size) & 3)))
                throw std::runtime_error("Invalid DOL section");
            (i < 7 ? code : data).push_back({base, dol.substr(off, size)});
        }
        if (code.empty()) throw std::runtime_error("No DOL code");
        std::sort(code.begin(), code.end(), [](Section a, Section b) { return a.base < b.base; });
        for (size_t i = 1; i < code.size(); ++i)
            if (code[i - 1].contains(code[i].base)) throw std::runtime_error("Overlapping DOL code");
    }
    bool executable(uint32_t addr) const {
        if (addr & 3) return false;
        for (auto s : code) if (s.contains(addr)) return true;
        return false;
    }
};

// Within each source accept only one-to-one names. A higher-priority
// source owns both the name and its address, as in tools/names.py.
struct Candidates {
    Symbols by_name;
    std::unordered_map<uint32_t, std::string> by_addr;
    void add(const std::string& name, uint32_t addr) {
        auto& a = by_name.try_emplace(name, addr).first->second;
        auto& n = by_addr.try_emplace(addr, name).first->second;
        if (a != addr) a = 0;
        if (n != name) n.clear();
    }
    void apply(Symbols& names, std::unordered_set<uint32_t>& used) const {
        for (const auto& [name, addr] : by_name) {
            if (!addr || by_addr.at(addr) != name || names.contains(name) || used.contains(addr)) continue;
            names.emplace(name, addr);
            used.insert(addr);
        }
    }
};

Candidates exports(const Image& img, std::string_view sel) {
    Candidates out;
    const size_t start = be32(sel, 0x40), size = be32(sel, 0x44), strings = be32(sel, 0x48);
    if ((size & 15) || (size && (start < 0x58 || strings < 0x58)) ||
        start > sel.size() || size > sel.size() - start || strings > sel.size() || size / 16 > 65536)
        throw std::runtime_error("Invalid SEL export table");
    for (size_t i = start; i < start + size; i += 16) {
        // LastWorld.sel sections 1 and 2 refer to .init and .text.
        const auto section = be32(sel, i + 8);
        if (!section || section > 2 || section > img.code.size()) continue;
        const auto& text = img.code[section - 1];
        const auto offset = be32(sel, i + 4);
        const auto relative = be32(sel, i);
        if (relative >= sel.size() - strings) throw std::runtime_error("Invalid SEL name offset");
        const auto name = sel.substr(strings + relative, 1024);
        const auto length = name.find('\0');
        if (length == name.npos) throw std::runtime_error("Unterminated SEL export");
        if (length && offset < text.bytes.size() && !(offset & 3))
            out.add(std::string(name.substr(0, length)), text.base + offset);
    }
    return out;
}

// Index the SDK's "Name(...)" debug messages in data sections.
std::unordered_map<uint32_t, std::string> messages(const Image& img) {
    std::unordered_map<uint32_t, std::string> out;
    auto printable = [](unsigned char c) { return (c >= 32 && c <= 126) || c == '\n' || c == '\t'; };
    for (const auto& [base, data] : img.data) {
        for (size_t i = 0; i < data.size();) {
            const size_t start = i;
            while (i < data.size() && printable(data[i])) ++i;
            auto s = data.substr(start, i - start);
            if (i == data.size()) break;
            if (data[i++] || s.size() < 3) continue;
            const auto first = s.find_first_not_of(" \t\n");
            if (first == s.npos) continue;
            s.remove_prefix(first);
            const auto letter = s.find_first_not_of('_');
            if (letter == s.npos || s[letter] < 'A' || s[letter] > 'Z') continue;
            const auto end = s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_");
            if (end > 128) continue;
            const auto bracket = s.find_first_not_of(" \t\n", end);
            if (bracket != s.npos && s[bracket] == '(')
                out.emplace(base + start, s.substr(0, end));
        }
    }
    return out;
}

uint32_t direct_call(uint32_t pc, uint32_t word) {
    if ((word & 0xFC000003) != 0x48000001) return 0; // relative bl
    const uint32_t delta = (word & 0x03FFFFFC) ^ 0x02000000;
    return pc + delta - 0x02000000;
}

void discover(const Image& img, Symbols& names, std::unordered_set<uint32_t>& used) {
    const auto strings = messages(img);
    // Strong function starts only. A direct call target or prologue must
    // follow a terminator (possibly separated by alignment padding).
    auto starts = used;
    for (const auto& [base, code] : img.code)
        for (size_t i = 0; i < code.size(); i += 4)
            if (auto target = direct_call(base + i, be32(code, i)); target && img.executable(target))
                starts.insert(target);

    Candidates from_strings, inferred;
    std::unordered_set<uint32_t> vi_registrars;
    std::vector<std::pair<uint32_t, uint32_t>> audio_registrations;
    std::array<std::unordered_set<uint32_t>, 2> reads;
    const auto vi = names.find("__VIRetraceHandler"), done = names.find("DiscRead_Done");
    constexpr uint32_t read_a = 0x8059DC50, read_b = 0x8059DD4C;
    for (const auto& [base, code] : img.code) {
        std::array<uint32_t, 32> reg{};
        uint32_t function = 0;
        bool after_end = true;
        for (size_t i = 0; i < code.size(); i += 4) {
            const uint32_t pc = base + i, w = be32(code, i);
            if (!w) { reg = {}; continue; }
            const auto op = w >> 26, d = w >> 21 & 31, a = w >> 16 & 31;
            const bool prologue = (w >> 16) == 0x9421 || w == 0x7C0802A6; // stwu r1,...(r1) / mflr r0
            if (after_end) function = (!i || prologue || starts.contains(pc)) ? pc : 0;
            after_end = w == 0x4E800020 || w == 0x4E800420 || w == 0x4C000064 || (op == 18 && !(w & 1));
            if (const auto target = direct_call(pc, w); target && img.executable(target)) {
                // VI and DSP-AI use the same interrupt registration routine.
                // IRQ numbers follow libogc's gc/ogc/irq.h.
                if (vi != names.end() && reg[3] == 24 && reg[4] == vi->second)
                    vi_registrars.insert(target);
                if (reg[3] == 5 && img.executable(reg[4]))
                    audio_registrations.emplace_back(target, reg[4]);
                // Both blocking reads documented by tools/tls.cpp supply
                // DiscRead_Done as the fifth argument to DVDReadAsync.
                if (done != names.end() && reg[7] == done->second) {
                    // Scan at most one reader's length from each known start.
                    if (pc - read_a < read_b - read_a) reads[0].insert(target);
                    if (pc - read_b < read_b - read_a) reads[1].insert(target);
                }
            }
            // Track short, straight-line chains only. Zero denotes unknown
            // (including the literal 0, which can never be a pointer here).
            if (op == 16 || op == 18 || op == 19) { reg = {}; continue; }
            const uint32_t imm = static_cast<int16_t>(w);
            uint32_t value = 0;
            if (op == 15 && !a) reg[d] = w << 16;                        // lis
            else if (op == 14 && (!a || reg[a]))                         // li, addi
                value = reg[d] = (a ? reg[a] : 0) + imm;
            else if (op == 24 && reg[d]) value = reg[a] = reg[d] | (w & 0xFFFF); // ori
            else if (op == 31 && ((w >> 1) & 1023) == 444 && d == ((w >> 11) & 31))
                reg[a] = reg[d];                                        // mr
            else if (op >= 20 && op <= 29) reg[a] = 0;
            else if (op == 31) reg[a] = reg[d] = 0;
            else if (op == 46) reg = {};                                // lmw
            else if (op < 36 || (op >= 40 && op <= 43)) reg[d] = 0;
            if (op >= 33 && op <= 55 && (op & 1) && op != 47) reg[a] = 0; // update addressing
            if (value && function) {
                if (auto it = strings.find(value); it != strings.end()) from_strings.add(it->second, function);
            }
        }
    }
    from_strings.apply(names, used);
    if (vi_registrars.size() == 1)
        for (auto [target, addr] : audio_registrations)
            if (vi_registrars.contains(target)) inferred.add("__AIDHandler", addr);
    for (auto target : reads[0]) if (reads[1].contains(target)) inferred.add("DVDReadAsync", target);
    inferred.apply(names, used);
}
} // namespace

Symbols tls_symbols(const std::filesystem::path& game) {
    const auto dol = read_file(game / "sys/main.dol", 0x100, 64u << 20);
    Image img(dol);
    Symbols names;
    std::unordered_set<uint32_t> used;
    for (const auto& h : hooks) {
        if (!img.executable(h.address)) continue;
        names.emplace(h.name, h.address);
        used.insert(h.address);
    }
    const auto sel = game / "files/LastWorld.sel";
    if (std::filesystem::exists(sel)) exports(img, read_file(sel, 0x58, 8u << 20)).apply(names, used);
    discover(img, names, used);
    Symbols result;
    for (const auto& h : hooks) {
        if (!h.bind) continue;
        if (auto it = names.find(h.name); it != names.end()) result.emplace(h.name, it->second);
    }
    return result;
}

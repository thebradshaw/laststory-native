// Synthetic DOL and SEL. Nothing from a game installation is needed.
#include "symbols.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
namespace fs = std::filesystem;
struct Scratch {
    fs::path root;
    Scratch() {
        auto pattern = (fs::temp_directory_path() / "tls-symbols-XXXXXX").string();
        if (!mkdtemp(pattern.data())) throw std::runtime_error("Cannot create symbol test directory");
        root = pattern;
    }
    ~Scratch() { std::error_code ec; fs::remove_all(root, ec); }
};

void write(const fs::path& path, const std::string& bytes) {
    if (!std::ofstream(path, std::ios::binary).write(bytes.data(), bytes.size()))
        throw std::runtime_error("Cannot write symbol fixture");
}
void put(std::string& bytes, size_t offset, uint32_t word) {
    for (int i = 0; i < 4; ++i) bytes.at(offset + i) = char(word >> (24 - i * 8));
}

#define CHECK_SYMBOL(expr) do { if (!(expr)) throw std::runtime_error("Symbol test failed: " #expr); } while (0)
} // namespace

void test_symbols() {
    std::puts("Manual hooks, SEL exports, debug names, audio and disc callbacks");
    Scratch tmp;
    fs::create_directories(tmp.root / "sys");
    fs::create_directories(tmp.root / "files");
    const auto dol_path = tmp.root / "sys/main.dol", sel_path = tmp.root / "files/LastWorld.sel";
    std::string dol(0x900, '\0');
    auto section = [&](int n, uint32_t offset, uint32_t base, uint32_t size) {
        put(dol, 4 * n, offset);
        put(dol, 0x48 + 4 * n, base);
        put(dol, 0x90 + 4 * n, size);
    };
    constexpr uint32_t first = 0x80046390, second = 0x8059DC50;
    section(0, 0x100, first, 0x300);
    section(1, 0x400, second, 0x300);
    section(2, 0x700, 0x80602ED0, 4);
    section(3, 0x704, 0x805EDAE0, 0x84);
    section(7, 0x800, 0x80788000, 0x100);
    put(dol, 0xE0, first);
    dol.replace(0x800, 28, "WPADGetLatestIndexInBuf()   ");
    dol.replace(0x840, 25, " WPADGetRadioSensitivity(");
    dol.replace(0x880, 17, "WPADEnableMotor()");
    dol.replace(0x8C0, 20, "WPADIsMotorEnabled()");
    constexpr uint32_t ret = 0x4E800020, prologue = 0x9421FFF0;
    const auto call = [](uint32_t pc, uint32_t target) { return 0x48000001 | ((target - pc) & 0x03FFFFFC); };
    put(dol, 0x100, ret);
    put(dol, 0x108, ret);
    // Signed low half, then an unsigned OR. Each starts a new function.
    put(dol, 0x130, prologue);
    put(dol, 0x134, 0x3C808079);
    put(dol, 0x138, 0x38648000);
    put(dol, 0x13C, ret);
    put(dol, 0x140, 0x7C0802A6);
    put(dol, 0x144, 0x3CA08078);
    put(dol, 0x148, 0x60A58040);
    put(dol, 0x14C, ret);
    // Two different debug messages in one function are ambiguous.
    put(dol, 0x150, prologue);
    put(dol, 0x154, 0x3CA08078);
    put(dol, 0x158, 0x60A38080);
    put(dol, 0x15C, 0x60A480C0);
    put(dol, 0x160, ret);
    auto irq = [&](uint32_t offset, uint32_t number, uint32_t callback) {
        put(dol, offset, 0x38600000 | number);
        put(dol, offset + 4, 0x3C800000 | callback >> 16);
        put(dol, offset + 8, 0x60840000 | (callback & 0xFFFF));
        put(dol, offset + 12, call(first + offset - 0x100 + 12, first + 0x200));
    };
    irq(0x170, 24, 0x80602ED0);
    irq(0x180, 5, first + 0x220);
    for (auto offset : {0x400, 0x4FC}) {
        put(dol, offset, 0x3CA08004);
        put(dol, offset + 4, 0x38E56398);
        put(dol, offset + 8, call(second + offset - 0x400 + 8, first + 0x240));
        put(dol, offset + 12, ret);
    }
    write(dol_path, dol);

    std::string sel(0x100, '\0');
    put(sel, 0x40, 0x60);
    put(sel, 0x44, 0x80);
    put(sel, 0x48, 0x100);
    size_t at = 0x60;
    auto symbol = [&](std::string_view name, uint32_t offset, uint32_t index) {
        put(sel, at, sel.size() - 0x100);
        put(sel, at + 4, offset);
        put(sel, at + 8, index);
        at += 16;
        sel.append(name);
        sel.push_back('\0');
    };
    symbol("memcpy", 0x20, 1);
    symbol("strlen", 0x210, 2);
    symbol("WPADSaveConfig", 0x100, 1);
    symbol("WPADSaveConfig", 0x104, 1);
    symbol("WPADControlMotor", 8, 1);    // reserved by the manual table
    symbol("DiscRead_Done", 0x108, 1);  // manual name wins too
    symbol("KPADReadEx", 0x120, 1);
    symbol("unrelated", 0x120, 1);     // alias at same address
    write(sel_path, sel);
    auto names = tls_symbols(tmp.root);
    CHECK_SYMBOL(names.at("OSSaveContext") == 0x805EDAE0);
    CHECK_SYMBOL(names.at("OSLoadContext") == 0x805EDB60);
    CHECK_SYMBOL(names.at("DiscRead_Done") == first + 8);
    CHECK_SYMBOL(names.at("memcpy") == first + 0x20);
    CHECK_SYMBOL(names.at("strlen") == second + 0x210);
    CHECK_SYMBOL(names.at("WPADGetLatestIndexInBuf") == first + 0x30);
    CHECK_SYMBOL(names.at("WPADGetRadioSensitivity") == first + 0x40);
    CHECK_SYMBOL(names.at("__AIDHandler") == first + 0x220);
    CHECK_SYMBOL(names.at("DVDReadAsync") == first + 0x240);
    for (auto missing : {"KPADReadEx", "WPADSaveConfig", "WPADEnableMotor", "WPADIsMotorEnabled",
                         "WPADControlMotor", "OSCreateThread"})
        CHECK_SYMBOL(!names.contains(missing));

    fs::remove(sel_path);
    irq(0x190, 5, first + 0x224);  // ambiguous second audio callback
    put(dol, 0x500, 0x38E5639C);  // wrong callback in the second reader
    write(dol_path, dol);
    names = tls_symbols(tmp.root);
    CHECK_SYMBOL(!names.contains("DVDReadAsync") && !names.contains("__AIDHandler") && !names.contains("memcpy"));
    auto invalid = [&] {
        try { tls_symbols(tmp.root); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    put(sel, 0x60, 0xFFFFFFFC);
    write(sel_path, sel);
    CHECK_SYMBOL(invalid());
    fs::remove(sel_path);
    put(dol, 0x00, 0xFFFFFFFC);
    write(dol_path, dol);
    CHECK_SYMBOL(invalid());
}

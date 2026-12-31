// Verify DOL loading, mapped instruction execution and native hooks as one unit.
// Deliberately outside the public Android import path (which requires SLSEXJ).
#include "portable.h"
#include "boot.h"
#include "rt.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
PPCFunc wrapped;
void wrap(PPCContext& c) {
    c.r[3] += 10;
    wrapped(c);
}
void put(std::string& bytes, size_t at, uint32_t v) {
    for (size_t i = 0; i < 4; ++i) bytes.at(at + i) = char(v >> (24 - i * 8));
}
void write(const fs::path& file, const std::string& bytes) {
    if (!std::ofstream(file, std::ios::binary).write(bytes.data(), bytes.size()))
        throw std::runtime_error("Cannot write boot test files");
}
} // namespace

void test_portable() {
    auto tmp = (fs::temp_directory_path() / "tls-boot-XXXXXX").string();
    if (!mkdtemp(tmp.data())) throw std::runtime_error("Cannot create test directory");
    const fs::path sys = fs::path(tmp) / "sys";
    fs::create_directories(sys);
    constexpr uint32_t pc = 0x80004100u, ret = 0x4e800020;
    std::string boot(0x440, '\0'), fst(12, '\0'), dol(0x180, '\0');
    boot.replace(0, 6, "TSTE00");
    put(boot, 0x420, 0x1000);
    put(boot, 0x424, 0x2000);
    put(boot, 0x42c, 3);
    put(fst, 0, 0x01000000);
    put(fst, 8, 1);
    put(dol, 0, 0x100);
    put(dol, 0x48, pc);
    put(dol, 0x90, 0x80);
    put(dol, 0xe0, pc);
    put(dol, 0x100, 0x38600000); // li r3,0
    put(dol, 0x104, 0x4800001d); // bl +0x1c
    put(dol, 0x108, 0x4200fffc); // bdnz -4
    put(dol, 0x10c, 0x2c030021); // cmpwi r3,33
    put(dol, 0x110, 0x41820008); // beq +8
    put(dol, 0x114, 0x3860ffff); // li r3,-1 if the loop went wrong
    put(dol, 0x118, 0x90640000); // stw r3,0(r4)
    put(dol, 0x11c, ret);
    put(dol, 0x120, 0x7c0802a6); // mflr r0
    put(dol, 0x124, 0x4800000d); // bl +12 (nested interpreted call)
    put(dol, 0x128, 0x7c0803a6); // mtlr r0
    put(dol, 0x12c, ret);
    put(dol, 0x130, 0x38630001); // addi r3,r3,1
    put(dol, 0x134, ret);
    write(sys / "main.dol", dol);
    write(sys / "boot.bin", boot);
    write(sys / "fst.bin", fst);
    write(sys / "bi2.bin", std::string(8192, '\0'));
    const auto entry = boot_disc(tmp.c_str());
    fs::remove_all(tmp);
    assert(entry == pc);
    tls_prepare({{"adjust", pc + 0x20}});
    assert(ppc_symbol("adjust") == pc + 0x20);
    assert(!ppc_hook("unknown", wrap));
    wrapped = ppc_hook("adjust", wrap);
    assert(wrapped);
    PPCContext c{};
    c.r[4] = 0x90004300;
    c.ctr = 3;
    ppc_call_indirect(c, entry);
    assert(ld32(c.r[4]) == 33 && c.ctr == 0 && c.cr[2]);
    // Check register dispatch, including a tail call to a hook and its
    // original. Modified guest instructions must be visible immediately.
    st32(pc + 0x30, 0x38630002);
    st32(pc, 0x4e800421); // bctrl
    st32(pc + 4, 0x4e800420); // bctr
    c.ctr = pc + 0x20;
    ppc_call_indirect(c, pc);
    assert(c.r[3] == 57 && c.lr == pc + 4);
    st32(0x90004500, 0x4e800021); // blrl
    st32(0x90004504, ret);
    c.lr = pc + 0x20;
    ppc_call_indirect(c, 0x90004500);
    assert(c.r[3] == 69 && c.lr == 0x90004504);
    st32(pc, 0x429f0005);  // bcl 20,31,+4 (get PC)
    st32(pc + 4, 0x4d820020); // beqlr
    st32(pc + 8, 0x38600000);
    st32(pc + 12, ret);
    ppc_call_indirect(c, pc);
    assert(c.r[3] == 69 && c.lr == pc + 4);
    // A taken branch to an rfi restores SRR0 and SRR1.
    st32(pc, 0x4c000064);
    c.spr[26] = pc + 0x30;
    c.spr[27] = 0x2;
    ppc_call_indirect(c, pc);
    assert(c.r[3] == 71 && c.msr == 2);
    tls_prepare({});
    std::puts("PASS   DOL boot, branches, nested and native calls, MEM2 execution");
}

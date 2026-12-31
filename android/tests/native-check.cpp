// Standalone check against the probe APK's two .so files, without an Activity.
#include "mem.h"
#include "rt.h"
#include <unistd.h>

int main() {
    std::printf("Android page size %ld\n", sysconf(_SC_PAGESIZE));
    if (!mem_init()) {
        std::puts("Cannot reserve PPC memory");
        return 1;
    }
    PPCContext c{};
    c.r[3] = 0x80008000;
    c.r[4] = 0x90008000;
    st32(c.r[3], 0x123456fe);
    ppc_call_indirect(c, 0x80004000);
    std::printf("MEM1=%08x MEM2=%08x bytes %02x ... %02x\n",
                ld32(c.r[3]), ld32(c.r[4]), ld8(c.r[4]), ld8(c.r[4] + 3));
    if (ld32(c.r[4]) != 0x123456ff || ld8(c.r[4]) != 0x12 || ld8(c.r[4] + 3) != 0xff) return 2;
    std::puts("PASS PowerPC dispatch and big-endian memory (APK libmain.so)");
}

// ARM64 smoke test. Link the generated four-instruction fixture with WiiKit's
// actual compiled dispatcher. If it consults the hybrid path, abort immediately.
#include "rt.h"
#include "mem.h"
#include "portable.h"
#include <cassert>
#include <cstdlib>
#include <cstdio>

bool tls_portable = false;
void tls_call(PPCContext&, uint32_t) { std::abort(); }
uint32_t rso_virtual(uint32_t) { return 0; }

int main() {
    assert(mem_init());
    PPCContext c{};
    c.r[3] = 0x80008000;
    c.r[4] = 0x90008000;
    assert(ppc_lookup(0x80004000) != nullptr);
    for (unsigned i = 0; i < 4096; ++i) {
        const uint32_t x = i * 0x01234567u;
        st32(c.r[3], x);
        ppc_call_indirect(c, 0x80004000);
        assert(ld32(c.r[4]) == x + 1);
    }
    std::puts("PASS   4096 compiled calls without JIT or interpreter");
}

// No disc, hardware or Android logging service in this standalone test.
const RsoModule* rso_module_at(uint32_t) { return nullptr; }
uint32_t ppc_mmio_read(uint32_t, int) { std::abort(); }
void ppc_mmio_write(uint32_t, uint32_t, int) { std::abort(); }
void ppc_gather32(uint32_t) { std::abort(); }
#ifdef __ANDROID__
#include <android/log.h>
extern "C" int __android_log_vprint(int, const char*, const char* f, va_list v) {
    return std::vfprintf(stderr, f, v);
}
#endif

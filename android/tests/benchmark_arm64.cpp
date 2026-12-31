// Standalone validation for the private NDK recompiler archive. Link to the
// same generated functions and static dispatcher as the app. Hardware access
// and interpreter entry abort. Only the segment lookup and transform
// functions are called directly. No save, assets or device are needed.
#include "rt.h"
#include "benchmark_event.h"
#include "mem.h"
#include "portable.h"
#include <android/log.h>
#include <array>
#include <cstring>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cmath>

extern const PPCFuncEntry g_ppc_funcs[];
extern const size_t g_ppc_nfuncs;
extern const PPCHook g_ppc_hooks[];
bool tls_portable = false;
void tls_call(PPCContext&, uint32_t) { std::abort(); }
uint32_t tls_symbol(const char*) { std::abort(); }
PPCFunc tls_hook(const char*, PPCFunc) { std::abort(); }
void ppc_gather32(uint32_t) { std::abort(); }
double tls_speed(uint32_t) { std::abort(); }
double tls_unspeed() { std::abort(); }
uint32_t tls_count(uint32_t, uint32_t, uint32_t) { std::abort(); }
extern "C" int __android_log_vprint(int, const char*, const char*, va_list) { return 0; }
int main(int argc, char** argv) {
    assert(mem_init());
    assert(g_ppc_nfuncs > 1);
    for (size_t i=0; i<g_ppc_nfuncs; ++i) {
        const auto& ent=g_ppc_funcs[i];
        assert(ent.fn && ppc_lookup(ent.addr)==ent.fn);
        assert(i==0 || ent.addr>g_ppc_funcs[i-1].addr);
    }
    unsigned nh=0;
    const PPCHook* matrix[2]{};
    for (auto h=g_ppc_hooks; h->name; ++h) {
        assert(h->slot && h->orig && ppc_lookup(h->addr));
        ++nh;
        if (!strcmp(h->name,"PSMTXConcat")) matrix[0]=h;
        if (!strcmp(h->name,"PSMTXMultVec")) matrix[1]=h;
    }
    printf("Checked %zu static dispatch entries, %u hooks\n",g_ppc_nfuncs,nh);
    if (argc!=2) { std::fputs("Expected path to the matching main.dol\n", stderr); return 1; }
    uint32_t entry=mem_load_dol(argv[1]);
    assert(entry && ppc_lookup(entry));
    puts("Verified executable entry and loaded global data");
    assert(ppc_lookup(0x80004000) || g_ppc_nfuncs>17000);
    assert(matrix[0] && matrix[1]);
    rt_game_install();
    // Compare native detection against the actual translated scene lookup.
    auto lookup = ppc_lookup(0x80541214u);
    assert(lookup);
    const uint32_t manager=0x90200000, seq=0x90210000, cuts=0x90220000;
    st32(manager+0x70,seq);
    st32(seq+0x50,1);
    st32(seq+0x190,33);
    st32(seq+0x194,10);
    st32(seq+0xb8,cuts);
    unsigned n=0;
    for(int count=-2;count<=40;count++) {
        st32(seq+0xbc,0xaaaa0000u | uint16_t(count));
        for (int idx=-3;idx<=45;++idx) {
            st32(seq+0x1a0,idx);
            for(int mode=0;mode<=4;++mode){
                if (idx>=0) {
                    st32(cuts+idx*8,0x90230000+idx*32);
                    st32(0x90230000+idx*32+0x10,mode);
                }
                PPCContext ctx{};ctx.r[3]=seq;
                lookup(ctx);
                auto e=tls_bench::read_event(manager);
                assert(e.active && e.eligible==(ctx.r[3]!=0 && ld32(ctx.r[3]+0x10)==3));
                ++n;
            }
        }
    }
    printf("Checked %u scene lookup cases against the translated ARM64 code\n",n);

    const uint32_t lhs=0x81380000u,rhs=0x81390000u,a=0x90060000u,b=0x90070000u;
    unsigned mismatches=0;
    uint32_t seed=817;
    auto sample=[&](){ seed=seed*1664525u+1013904223u; return (float(int(seed%200001)-100000)/13007.0f); };
    for(int j=0;j<4096;++j) {
        PPCContext base{};
        base.r[1]=0x81700000;
        base.r[3]=lhs; base.r[4]=rhs;
        for(int k=0;k<12;++k){st32(lhs+4*k,as_u32(sample()));st32(rhs+4*k,as_u32(sample()));}
        for(int op=0;op<=1;++op){
            const auto& h=*matrix[op];
            assert(*h.slot && *h.slot!=h.orig);
            PPCContext c=base;
            c.r[5]=a; h.orig(c);
            c=base; c.r[5]=b; ppc_call_indirect(c,h.addr);
            if(std::memcmp(host(a),host(b),op?12:48)){
                if(!mismatches)printf("First differing iteration %u op %u\n",j,op);
                ++mismatches;
            }
        }
    }
    printf("8192 ARM64 static vs NEON transform calls, %u differences\n",mismatches);
    return mismatches?2:0;
}

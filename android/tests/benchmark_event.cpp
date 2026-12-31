#include <cassert>
#include <cstdint>
#include <cstdio>
#include <unordered_map>

// Every unexpected guest read (including a stale pointer) fails the test.
static std::unordered_map<uint32_t, uint32_t> guest;
static uint32_t ld32(uint32_t address) { return guest.at(address); }
#include "benchmark_event.h"

int main() {
    using tls_bench::read_event;
    constexpr uint32_t manager = 0x80010000, seq = 0x90010000;
    constexpr uint32_t cuts = 0x90020000, cut = 0x80020000;
    auto read = [] { return read_event(manager); };
    assert(!read_event(0).active && !read_event(0x817ffffc).active);
    guest[manager + 0x70] = 0x93fffffc;
    assert(!read().active);
    guest[manager + 0x70] = seq;
    guest[seq + 0x50] = 1;
    guest[seq + 0x190] = 27;
    guest[seq + 0x194] = 5;
    guest[manager + 0xc4] = 0;
    assert(read().active && read().id == 27 && !read().eligible && !read().accelerated);

    guest[seq + 0x194] = 10;
    guest[seq + 0xbc] = 0xaaa00002;
    guest[seq + 0x1a0] = 1;
    guest[seq + 0xb8] = cuts;
    guest[cuts + 8] = cut;
    for (uint32_t mode = 0; mode < 5; ++mode) {
        guest[cut + 0x10] = mode;
        assert(read().eligible == (mode == 3) && !read().accelerated);
    }
    guest[cut + 0x10] = 3;
    guest[manager + 0xb4] = std::bit_cast<uint32_t>(2.f);
    assert(!read().accelerated);
    guest[manager + 0xc4] = 1;
    assert(read().eligible && read().accelerated);
    guest[manager + 0xb4] = std::bit_cast<uint32_t>(1.f);
    assert(!read().accelerated);
    guest[manager + 0xc4] = 0;

    guest[seq + 0x50] = 3;
    assert(read().active && !read().eligible);
    guest[seq + 0x50] = 1;
    guest[seq + 0x1a0] = 0xffffffff;
    assert(!read().eligible);
    guest[seq + 0x1a0] = 2;
    assert(!read().eligible);
    guest[seq + 0x1a0] = 1;
    guest[cuts + 8] = cut + 1;
    assert(!read().eligible);
    guest[seq + 0xb8] = 0x817ffff8;
    assert(!read().eligible);
    for (uint32_t state : {0u, 13u, 14u}) {
        guest[seq + 0x194] = state;
        assert(!read().active && !read().eligible);
    }
    guest[manager + 0x70] = 0;
    assert(!read().active);
    std::puts("PASS   Event loading, cut eligibility, fast-forward confirmation and exit");
}

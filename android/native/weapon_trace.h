#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

// Only armed by the one-shot recording launch. Single renderer writer.
namespace tls_weapon {
inline constexpr uint32_t stride=524288, capacity=120, invalid=UINT32_MAX;
inline constexpr size_t bytes=64+size_t(stride)*capacity;
struct Header {
    char magic[8];
    uint32_t version, slot_bytes, slots, reserved;
    uint64_t session, last, pad[3];
};
struct Frame {
    uint64_t sequence, frame;
    uint32_t loads, parts, flags, skipped; // midpoint, reset
    float crop[4];
    uint32_t views, dropped_loads, reserved[2];
};
struct Load {
    uint32_t tag, owner, row, view; // 0 tag denotes a view command
    float root[3], matrix[12];
};
struct Part {
    uint64_t key, mesh;
    uint32_t draw, owner, tag, row, view, load, flags, count;
    // Device transforms in the real draw, before draw corrections at
    // the midpoint, and after all position corrections at the midpoint.
    float raw[12], pre[12], middle[12];
    float vp[4], lens[4], mid_lens[4], point[6][3];
    uint32_t vertices, material;
};
static_assert(sizeof(Header)==64 && sizeof(Frame)==64 && sizeof(Load)==76 && sizeof(Part)==320);

inline bool valid(const Header& h) {
    return !std::memcmp(h.magic,"TLSWPN40",8) && h.version==1 && h.slot_bytes==stride &&
        h.slots==capacity && h.session && h.last && h.last<UINT64_MAX-1;
}
inline size_t offset(uint64_t n) { return sizeof(Header)+size_t((n-1)%capacity)*stride; }
inline size_t used(const Frame& f) {
    return sizeof(Frame)+sizeof(Load)*size_t(f.loads)+sizeof(Part)*size_t(f.parts);
}
} // namespace tls_weapon

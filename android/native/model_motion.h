#pragma once
#include <bit>
#include <cstdint>
#include <cmath>

// US game only. The model culling pass and Model_DrawShapeMtx can be
// separated by material sorting. Join them by the instance's XF palette,
// never by material, shape alone, palette row zero or order of submission.
// All of this cache lives on the game side of the command stream.
namespace tls_model {
struct Instance {
    uint32_t frame, model, palette, skeleton;
};
struct Origin {
    uint32_t model{};
    uint32_t palette{};
    uint32_t position[3]{};
    uint32_t skeleton{};
    // An indexed skin uses one row across several shapes.
    uint64_t matrix_key(uint32_t src) const {
        constexpr uint64_t mul = 0x9E3779B97F4A7C15ull;
        uint64_t key = (uint64_t(model) << 32 | src) * mul ^ palette;
        return key * mul ^ skeleton;
    }
    bool owns(uint32_t src) const {
        return model && src >= palette && (src-palette)%48 == 0 &&
               (src-palette)/48 < 4096 && valid(src, 48);
    }
    static bool valid(uint32_t p, uint32_t bytes) {
        return !(p & 3) && ((p >= 0x80000000 && p <= 0x81800000 - bytes) ||
                            (p >= 0x90000000 && p <= 0x94000000 - bytes));
    }
};
inline Instance owners[2048]{};
inline uint32_t frame = 1;
inline Origin current;
inline Instance& slot(uint32_t palette) {
    return owners[(palette * 0x9e3779b9u) >> 21];
}

template<typename Read>
inline void remember(uint32_t model, uint32_t matrix, Read load) {
    if (!Origin::valid(model, 0x5c) || matrix != model+8) return;
    const uint32_t base = load(model+0x58);
    if (!Origin::valid(base, 48)) return;
    const uint32_t skeleton = load(model+0x3c);
    auto& s = slot(base);
    // A reused scratch buffer or a hash collision is not a stable identity.
    if (s.frame == frame && (s.palette != base || s.model != model || s.skeleton != skeleton)) {
        s.model = 0;
        return;
    }
    s = {frame, model, base, skeleton};
}

template<typename Read>
inline Origin lookup(uint32_t base, Read load) {
    const auto& s = slot(base);
    if (!s.model || s.palette != base || s.frame != frame ||
        load(s.model+0x58) != base || load(s.model+0x3c) != s.skeleton) return {};
    Origin out{s.model, base};
    out.skeleton = s.skeleton;
    for (int j=0; j<3; ++j) {
        uint32_t v = load(s.model + 0x14 + j*16);
        if (!(std::abs(std::bit_cast<float>(v)) < 1.e7f)) return {};
        out.position[j] = v;
    }
    return out;
}
} // namespace tls_model

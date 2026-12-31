// CPU fallback for DDS formats that are optional or absent on OpenGL ES.
// Called only on the texture loader, never from the game or rendering thread.
#pragma once

#include "hdtex.h"
#include <cstring>
#include <fstream>

// https://github.com/iOrange/bcdec/tree/80859ed3b7afb1c527a2a99d70c61457bea72d0c
// MIT licence, see bcdec/LICENSE.
#define BCDECDEF static inline
#define BCDEC_IMPLEMENTATION
#include "bcdec/bcdec.h"
#undef BCDEC_IMPLEMENTATION
#undef BCDECDEF

namespace tls_hd {
using Decode = void (*)(const void*, void*, int);

inline void expand(Decode decode, const uint8_t* src, uint8_t* dst, int w, int h) {
    const int step = decode == bcdec_bc1 ? 8 : 16;
    for (int y = 0; y < h; y += 4) {
        for (int x = 0; x < w; x += 4, src += step) {
            uint8_t* p = dst + (y * w + x) * 4;
            if (w - x >= 4 && h - y >= 4) {
                decode(src, p, w * 4);
            } else {
                // DDS pads each mip to full blocks, including the 2x2 and 1x1 tail.
                alignas(unsigned int) uint8_t tile[64];
                decode(src, tile, 16);
                for (int r = 0; r < std::min(4, h - y); ++r)
                    std::memcpy(p + r * w * 4, tile + r * 16, std::min(4, w - x) * 4);
            }
        }
    }
}

// Reserve the entire RGBA chain once. Read only the current compressed mip
// into scratch space, so even a 4096x4096 DXT3 image needs at most 16 MiB
// of scratch and no decode/re-encode pass when making its missing levels.
inline bool read_levels(std::ifstream& f, size_t remaining, HdPicture& out, int listed,
                        int full, Decode decode, bool bgra) {
    if (remaining < out.bytes(0)) return false;
    const size_t first = out.bytes(0);
    out.gl_format = 0x8058; // GL_RGBA8
    size_t total = 0;
    for (int l = 0; l < full; ++l) total += out.bytes(l);
    out.data.reserve(total);
    std::vector<uint8_t> scratch(decode ? first : 0);
    for (int l = 0; l < listed; ++l) {
        const int w = std::max(1, out.w >> l), h = std::max(1, out.h >> l);
        const size_t n = decode ? size_t((w + 3) / 4) * ((h + 3) / 4) * (decode == bcdec_bc1 ? 8 : 16)
                                : out.bytes(l);
        if (n > remaining) break;
        out.at.push_back(out.data.size());
        out.data.resize(out.data.size() + out.bytes(l));
        uint8_t* p = out.data.data() + out.at.back();
        if (!f.read(reinterpret_cast<char*>(decode ? scratch.data() : p), n)) return false;
        if (decode) expand(decode, scratch.data(), p, w, h);
        if (bgra) for (size_t i = 0; i < n; i += 4) std::swap(p[i], p[i + 2]);
        remaining -= n;
    }
    out.levels = int(out.at.size());
    return out.levels > 0;
}
} // namespace tls_hd

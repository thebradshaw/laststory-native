#pragma once
#include "motion_log.h"
#include <algorithm>
#include <cmath>
#include <cstring>

// Cross-check the final animated point, after all tag, pose and material
// matching. Keep the numeric rule identical in live play and offline replay.
// Endpoints are brought to one camera and one model origin. A fast camera
// pan or a running actor therefore cannot by itself trip the test.
namespace tls_guard {
using tls_motion_log::Sample;
enum : unsigned {
    Suspect=1, Repaired=2, Previous=4, Seam=8, Anchored=16, Indexed=32,
    Untagged=64, Remapped=128, Duplicate=256, Kept=512, NoCamera=1024, Shared=2048, Rigid=4096
};
struct Point {
    float x,y,z;
    Point operator-(Point b) const { return {x-b.x,y-b.y,z-b.z}; }
    float norm2() const { return x*x+y*y+z*z; }
};
inline Point apply(const float* m, Point x) {
    auto row = [&](int r) { return m[r]*x.x+m[r+1]*x.y+m[r+2]*x.z+m[r+3]; };
    return {row(0),row(4),row(8)};
}
inline Point unpack(const float* p) { return {p[0], p[1], p[2]}; }
inline void pack(float* p, Point x) { p[0]=x.x; p[1]=x.y; p[2]=x.z; }

struct Decision {
    float score{}, limit{};
    bool flagged() const { return score > limit; }
};
// Pixel-equivalent 3-D distances at the current subject depth. A real
// rotation can travel off the chord. Allow substantially more than the
// arc correction itself, then require a large excursion in screen units.
// With no matching old mesh demand strong distortion of a connected edge.
inline Decision evaluate(const Sample& s, bool final=false) {
    const float* v = s.payload;
    const Point a = apply(v, unpack(v+48));
    const Point b = apply(v+12, unpack(v+51));
    const Point h = apply(v+(final?36:24), unpack(v+51));
    if (!(b.z < -1.e-4f && h.z < -1.e-4f)) return {};
    const float lens = std::abs(v[68]), scale = .5f*lens*s.height/(-b.z);
    if (!(scale>0 && scale<1.e7f)) return {};
    const bool old = (s.flags & Previous) && a.z < -1.e-4f;
    const float d = std::sqrt((h-b).norm2()) * scale;
    Decision best{d, .055f*s.height + d}; // measured, without corroboration
    if (old) {
        const Point expected{.5f*(a.x+b.x),.5f*(a.y+b.y),.5f*(a.z+b.z)};
        const float path = std::sqrt((a-b).norm2())*scale;
        const float off = std::sqrt((h-expected).norm2())*scale;
        // A draw already at the carried endpoint cannot be improved by
        // carrying it again, even if the entire previous pose was far away.
        best = {std::min(off, 1.5f*d), std::max(.028f*s.height, .45f*path + .010f*s.height)};
    }
    if (s.flags & Seam) {
        const Point q0 = unpack(v+54), q1 = unpack(v+57), qh = unpack(v+(final?63:60));
        const float current = (b-q1).norm2();
        const float endpoint = old ? std::max(current,(a-q0).norm2()) : current;
        const float stretched = std::sqrt((h-qh).norm2()) * scale;
        const float tolerance = std::max((old ? .036f : .050f)*s.height,
                    (old ? 1.90f : 2.40f)*std::sqrt(endpoint)*scale + .012f*s.height);
        if (stretched - tolerance > best.score - best.limit)
            best = {stretched,tolerance};
    }
    if (!(std::isfinite(best.score) && std::isfinite(best.limit))) return {};
    return best;
}
} // namespace tls_guard

#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

// Position units and the unitless orientation of a prop have different noise
// floors. Scaling both by its distance from the world origin can round the
// entire turn of a small mesh to zero on every second picture.
inline float tls_position_noise(float scale) {
    // Leave room for the round trip through the view and inverse view.
    // A percentage of world position can exceed an entire walking step.
    return std::max(1.e-5f, 8.f * std::numeric_limits<float>::epsilon() * scale);
}

inline bool tls_world_still(const float* a, const float* b, float position_scale) {
    float scale = 0.f, delta = 0.f;
    for (int r = 0; r < 12; r += 4) {
        if (!(std::fabs(a[r+3] - b[r+3]) <= tls_position_noise(position_scale))) return false;
        for (int i = r; i < r + 3; ++i) {
            scale = std::max(scale, std::fabs(b[i]));
            const float d = std::fabs(a[i] - b[i]);
            if (!std::isfinite(d)) return false;
            delta = std::max(delta, d);
        }
    }
    return delta <= 1.e-4f * scale;
}

// Require equally scaled orthogonal bases with the same handedness.
// Both can be mirrored. A change of handedness is never a rigid turn.
inline bool tls_rigid_turn(const float* a, const float* b, bool limit_angle = true) {
    auto dot = [](const float* x, const float* y) {
        return x[0]*y[0] + x[1]*y[1] + x[2]*y[2];
    };
    const float s2 = dot(a, a);
    if (!(s2 > 1.e-12f && std::isfinite(s2))) return false;
    const float eps = 1.e-3f * s2;
    bool mirrored = false;
    for (const float* m : {a, b}) {
        for (int r = 0; r < 12; r += 4) {
            if (!(std::fabs(dot(m+r, m+r) - s2) <= eps)) return false;
            if (!(std::fabs(dot(m+r, m+(r+4)%12)) <= eps)) return false;
        }
        const float det = m[0] * (m[5]*m[10] - m[6]*m[9])
                        - m[1] * (m[4]*m[10] - m[6]*m[8])
                        + m[2] * (m[4]*m[9] - m[5]*m[8]);
        if (!std::isfinite(det) || det == 0.f) return false;
        if (m == a) mirrored = det < 0.f;
        else if (mirrored != (det < 0.f)) return false;
    }
    // Trace of the relative turn is 1 + 2 cos(theta). Respect the
    // interpolator's existing 120-degree limit before accepting the pair.
    return !limit_angle || dot(a, b) + dot(a+4, b+4) + dot(a+8, b+8) > 0.f;
}

// If a mesh's extra material pass loads the exact same transform, a
// change of pass count is not an extra moving object. Compare the real
// copies bit for bit and keep the search bounded for particle groups.
template<class Loads>
inline bool tls_same_pose(const Loads& loads) {
    if (loads.empty() || loads.size() > 8) return false;
    for (size_t i = 1; i < loads.size(); ++i)
        if (loads[i] != loads.front()) return false;
    return true;
}

// The PC matcher compares motion with distance plus a nonnegative
// contribution from mesh size. Distance alone can already prove a match.
// For partial scans the largest radius seen so far is also a lower bound.
// Zero or nonfinite scales need the full original scan (0 * inf is NaN).
template<class Vertex, class Enough>
inline float tls_match_extent(const uint8_t* pieces, uint32_t npieces, float scale, Enough enough) {
    const bool monotone = scale > 0 && std::isfinite(scale);
    if (monotone && enough(0.f)) return 0;
    float r2 = 0;
    for (uint32_t i = 0, seen = 0; i < npieces && seen < 512; ++i) {
        uint32_t k;
        std::memcpy(&k, pieces, 4);
        pieces += 4;
        const auto end = std::min(k, 512u - seen);
        for (uint32_t j = 0; j < end; ++j) {
            // VC_DRAW byte records need not align float fields.
            float p[3];
            std::memcpy(p, pieces + size_t(j) * sizeof(Vertex) + offsetof(Vertex, pos), sizeof p);
            r2 = std::max(r2, p[0]*p[0] + p[1]*p[1] + p[2]*p[2]);
        }
        seen += end;
        if (i == 0 && npieces > 1 && seen < 512 && monotone && enough(std::sqrt(r2) * scale))
            return std::sqrt(r2) * scale;
        pieces += size_t(k) * sizeof(Vertex);
    }
    return std::sqrt(r2) * scale;
}

// A static match also satisfies the wider acceptance threshold. Without a
// camera estimate the only decision is acceptance.
template<class Vertex>
inline float tls_motion_extent(const uint8_t* pieces, uint32_t npieces, float scale,
                               float distance, float motion2, bool camera) {
    return tls_match_extent<Vertex>(pieces, npieces, scale, [=](float radius) {
        const float limit = camera ? 0.02f * radius + 0.002f * distance
                                   : 0.5f * radius + 0.01f * distance;
        return motion2 <= limit * limit;
    });
}

template<class Vertex>
inline bool tls_place_match(const uint8_t* pieces, uint32_t npieces, float scale,
                            float distance, float best) {
    auto close = [=](float radius) { return best <= 0.25f * radius + 0.005f * distance; };
    return close(tls_match_extent<Vertex>(pieces, npieces, scale, close));
}

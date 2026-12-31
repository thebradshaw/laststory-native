// Run after staging WiiKit. Add --bench to time the CPU matching step.
// c++ -std=c++20 -O3 -UNDEBUG -ffp-contract=off -Iandroid/native -Ibuild/android/stage/wiikit/runtime android/tests/draw_match.cpp -o /tmp/draw-match
#include "draw_match.h"
#include "video.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <string_view>

namespace {
struct Mesh {
    std::vector<uint8_t> rec;
    uint32_t pieces = 0;
    void add(uint32_t count, float size, std::mt19937& rng) {
        ++pieces;
        const auto start = rec.size();
        rec.resize(start + 4 + count * sizeof(GVtx));
        auto p = rec.data() + start;
        std::memcpy(p, &count, 4);
        std::uniform_real_distribution<float> pos(-1,1);
        for (unsigned j = 0; j < count; ++j) {
            GVtx v{};
            for (auto& c : v.pos) c = size * pos(rng);
            std::memcpy(p + 4 + j * sizeof v, &v, sizeof v);
        }
    }
};

// 0.13 always inspected up to 512 vertices from the start of the draw.
float original(const Mesh& mesh, float scale) {
    auto q = mesh.rec.data();
    float r2 = 0;
    for (uint32_t i = 0, k, seen = 0; i < mesh.pieces && seen < 512; ++i) {
        std::memcpy(&k, q, 4);
        const GVtx* v = reinterpret_cast<const GVtx*>(q + 4);
        for (uint32_t j = 0; j < k && seen < 512; ++j, ++seen)
            r2 = std::max(r2, v[j].pos[0] * v[j].pos[0] + v[j].pos[1] * v[j].pos[1] + v[j].pos[2] * v[j].pos[2]);
        q += 4 + (size_t)k * sizeof(GVtx);
    }
    return std::sqrt(r2) * scale;
}

struct Motion {
    float scale, distance, movement2;
    bool camera;
};

int decision(const Motion& m, float size) {
    const float limit = 0.5f * size + 0.01f * m.distance;
    if (m.movement2 > limit * limit && m.movement2 > 1e-6f) return 0;
    const float still = 0.02f * size + 0.002f * m.distance;
    return m.camera && m.movement2 <= still * still ? 1 : 2;
}

int optimized(const Mesh& mesh, const Motion& m) {
    return decision(m, tls_motion_extent<GVtx>(mesh.rec.data(), mesh.pieces, m.scale,
                                              m.distance, m.movement2, m.camera));
}

void verify_rotation() {
    using Pose = std::array<float,12>;
    for (const float scale : {.001f, .1f, 1.f, 10.f}) {
        auto pose = [=](float angle) {
            const float s = scale*std::sin(angle), c = scale*std::cos(angle);
            return Pose{c,-s,0,1024, s,c,0,0, 0,0,scale,0};
        };
        const Pose a = pose(0), turn = pose(1.5f);
        assert(tls_world_still(a.data(), pose(.00001f).data(), 1024));
        assert(!tls_world_still(a.data(), pose(.0125f).data(), 1024));
        Pose mirroredA = a, mirroredB = turn;
        for (auto i : {0, 4, 8}) {
            mirroredA[i] *= -1;
            mirroredB[i] *= -1;
        }
        assert(tls_rigid_turn(mirroredA.data(), mirroredB.data()));
        assert(!tls_rigid_turn(a.data(), mirroredB.data()));
        Pose moved = a;
        moved[3] += .000244140625f;
        assert(tls_world_still(a.data(), moved.data(), 1024));
        moved[3] += .025f;
        assert(!tls_world_still(a.data(), moved.data(), 1024));
        moved = a;
        moved[7] += 1;
        assert(!tls_world_still(a.data(), moved.data(), 1024));
        assert(tls_rigid_turn(a.data(), turn.data()));
        assert(!tls_rigid_turn(a.data(), pose(2.1f).data()));
        for (float stretch : {-1.f, 0.f, 1.25f, INFINITY, NAN}) {
            Pose other = turn;
            other[10] *= stretch;
            assert(!tls_rigid_turn(a.data(), other.data()));
            assert(!tls_rigid_turn(other.data(), a.data()));
        }
        Pose shear = turn;
        shear[2] += .01f * scale;
        assert(!tls_rigid_turn(a.data(), shear.data()));
    }
    using Loads = std::vector<std::array<uint32_t, 12>>;
    Loads copies(2);
    assert(tls_same_pose(copies));
    copies[1][11] = 1;
    assert(!tls_same_pose(copies));
    assert(!tls_same_pose(Loads()) && !tls_same_pose(Loads(9)));
    std::puts("PASS   Prop pivots, large coordinates, scale, shear, reflections and ambiguous turns");
}

void verify() {
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> value(0,100);
    size_t cases = 0;
    for (int i = 0; i < 1000; ++i) {
        Mesh mesh;
        if (i % 3 == 0) mesh.add(0, 1, rng);
        if (i % 2) mesh.add(1, 0.1f, rng);
        mesh.add((i % 7) ? rng() % 500 : 512, i % 61 == 0 ? NAN : value(rng), rng);
        if (i % 3) mesh.add(rng() % 350, i % 29 == 0 ? INFINITY : value(rng), rng);
        std::vector<uint8_t> unaligned(1 + mesh.rec.size());
        std::memcpy(unaligned.data() + 1, mesh.rec.data(), mesh.rec.size());
        for (float scale : {0.f, value(rng), 1e-25f, INFINITY, NAN}) {
            const float size = original(mesh, scale);
            const float distance = i % 11 ? value(rng) : 0;
            for (float limit : {0.f, 0.002f * distance, 0.01f * distance, 0.02f * size + 0.002f * distance,
                                0.5f * size + 0.01f * distance, 1e-3f, value(rng), NAN, INFINITY}) {
                const float d2 = limit * limit;
                for (float test : {d2, std::nextafter(d2, 0.f), std::nextafter(d2, INFINITY)}) {
                    for (bool cam : {false, true}) {
                        Motion m{scale, distance, test, cam};
                        assert(decision(m, size) == optimized(mesh, m));
                        const auto misaligned = tls_motion_extent<GVtx>(unaligned.data()+1, mesh.pieces,
                                                                       scale, distance, test, cam);
                        assert(decision(m, size) == decision(m, misaligned));
                        ++cases;
                    }
                }
            }
            const float at = 0.25f * size + 0.005f * distance;
            for (float best : {at, std::nextafter(at, 0.f), std::nextafter(at, INFINITY), 0.f, value(rng)}) {
                assert((best <= at) == tls_place_match<GVtx>(mesh.rec.data(), mesh.pieces, scale, distance, best));
                ++cases;
            }
        }
    }
    std::printf("PASS   %zu motion and place matches against 0.13, including thresholds and nonfinite inputs\n", cases);
}

using Clock = std::chrono::steady_clock;
template<bool fast>
[[gnu::noinline]] uint64_t run(const std::vector<Mesh>& meshes, const std::vector<Motion>& motions) {
    uint64_t result = 0;
    for (size_t i = 0; i < motions.size(); ++i) {
        const auto& m = motions[i];
        const auto& mesh = meshes[i];
        result = result * 31 + (fast ? optimized(mesh,m) : decision(m, original(mesh, m.scale)));
    }
    return result;
}

void bench(unsigned still) {
    std::mt19937 rng(54);
    std::vector<Mesh> meshes(1200);
    std::vector<Motion> motions;
    for (auto& mesh : meshes) {
        mesh.add(16, 1.f, rng);
        mesh.add(112, 2.f, rng);
        motions.push_back(Motion{1, 30, (rng() % 100 < still) ? 0.0001f : 0.81f, true});
    }
    const auto expected = run<false>(meshes, motions);
    std::array<std::vector<double>, 2> times;
    for (int i = 0; i < 106; ++i) {
        for (int j = 0; j < 2; ++j) {
            const int mode = (i+j) % 2;
            const auto start = Clock::now();
            const auto sum = mode ? run<true>(meshes, motions) : run<false>(meshes, motions);
            const auto end = Clock::now();
            assert(sum == expected);
            if (i >= 5) times[mode].push_back(std::chrono::duration<double, std::micro>(end-start).count());
        }
    }
    for (auto& t : times) std::sort(t.begin(), t.end());
    std::printf("1200 matched pairs x 128 vertices, %u%% stationary target, median CPU us before %.2f after %.2f\n",
                still, times[0][50], times[1][50]);
}
}

int main(int argc, char** argv) {
    verify_rotation();
    verify();
    if (argc == 2 && std::string_view(argv[1]) == "--bench")
        for (unsigned still : {0, 50, 90}) bench(still);
}

#include "draw_index.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string_view>
#include <unordered_map>

using List = std::vector<uint32_t>;
template<class T> using StdMap = std::unordered_map<uint64_t, T>;

static void compare() {
    std::mt19937_64 random(711);
    TlsDrawMap<List> index;
    TlsDrawMap<uint32_t> counts;
    StdMap<List> expected;
    std::vector<uint64_t> keys = {0, UINT64_MAX};
    for (int i = 1; i <= 4096; ++i) {
        keys.push_back(uint64_t(i) << 48);
        keys.push_back(random());
    }
    for (int step = 0; step < 96; ++step) {
        index.clear();
        counts.clear();
        expected.clear();
        for (auto key : keys) {
            assert(index.find(key) == index.end());
            assert(!counts.count(key));
        }
        const uint32_t n = step == 0 ? keys.size() : random() % 3000;
        for (uint32_t i = 0; i < n; ++i) {
            uint64_t key = step == 0 ? keys[i] : keys[random() % (1 + step * 27)];
            auto& list = expected[key];
            auto it = index.find(key);
            assert(index.count(key) == !list.empty());
            if (list.empty()) assert(it == index.end());
            else assert(it != index.end() && it->first == key && it->second == list);
            uint32_t old = counts[key]++;
            assert(old == list.size());
            index[key].push_back(i);
            list.push_back(i);
        }
        for (const auto& [key, list] : expected) {
            assert(index.find(key)->second == list);
            assert(counts.find(key)->second == list.size());
        }
    }
    index.clear();
    index[0].resize(8);
    index[1].resize(5000);
    auto capacity = index[0].capacity();
    index.clear();
    assert(index[42].empty() && index[42].capacity() == capacity);
    assert(index[43].empty() && index[43].capacity() <= 128);
}

// Model the two lookup tables, two count passes and the camera pass.
struct Draw { uint64_t key, loose; };
using Frames = std::array<std::vector<Draw>, 8>;
template<template<class> class Map>
static uint64_t replay(const Frames& frames, int repeats) {
    Map<List> prev, loose;
    Map<uint32_t> num, numLoose, occ, occLoose, camera;
    uint64_t sum = 0;
    for (int i = 0; i < repeats; ++i) for (const auto& frame : frames) {
        num.clear(); numLoose.clear();
        for (const Draw& d : frame) { ++num[d.key]; ++numLoose[d.loose]; }
        camera.clear();
        for (const Draw& d : frame) {
            auto k = camera[d.key]++;
            if (auto it = prev.find(d.key); it != prev.end() && it->second.size() == num[d.key])
                sum += it->second[k];
        }
        occ.clear(); occLoose.clear();
        for (const Draw& d : frame) {
            auto k = occ[d.key]++, l = occLoose[d.loose]++;
            if (auto it = prev.find(d.key); it != prev.end() && it->second.size() == num[d.key])
                sum += it->second[k];
            else if (auto jt = loose.find(d.loose); jt != loose.end() && jt->second.size() == numLoose[d.loose])
                sum += jt->second[l];
        }
        prev.clear(); loose.clear();
        for (uint32_t j = 0; j < frame.size(); ++j) {
            prev[frame[j].key].push_back(j);
            loose[frame[j].loose].push_back(j);
        }
    }
    return sum;
}

static void benchmark(int n) {
    std::mt19937_64 random(4523);
    Frames frames;
    for (int i = 0; i < n; ++i) {
        Draw d{random(), random()};
        if (i && i % 2) d.key = frames[0][random() % i].key;
        if (i && i % 6) d.loose = frames[0][random() % i].loose;
        for (auto& frame : frames)
            frame.push_back({random() % 10 == 0 ? random() : d.key, d.loose});
    }
    using Clock = std::chrono::steady_clock;
    constexpr int loops = 15;
    std::array<double, 7> baseline{}, candidate{};
    auto sample = [&](auto replayFrames, double& time) {
        auto start = Clock::now();
        auto sum = replayFrames(frames, loops);
        time = std::chrono::duration<double, std::micro>(Clock::now() - start).count() / (loops * frames.size());
        return sum;
    };
    for (unsigned i = 0; i < baseline.size(); ++i) {
        uint64_t a, b;
        if (i % 2 == 0) a = sample(replay<StdMap>, baseline[i]);
        b = sample(replay<TlsDrawMap>, candidate[i]);
        if (i % 2) a = sample(replay<StdMap>, baseline[i]);
        if (a != b) std::abort();
    }
    std::sort(baseline.begin(), baseline.end());
    std::sort(candidate.begin(), candidate.end());
    std::printf("%d synthetic draws, median us per frame, std %.1f scratch %.1f\n",
                n, baseline[3], candidate[3]);
}

int main(int argc, char** argv) {
    compare();
    std::puts("PASS   Draw counts and occurrence lists, key reuse, growth and oversized frame recovery");
    if (argc > 1 && std::string_view(argv[1]) == "--bench") {
        benchmark(1500);
        benchmark(2500);
    }
}

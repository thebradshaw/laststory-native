// Fake guest memory. Only the five fields read by the model hooks exist.
#include "model_motion.h"
#include <cassert>
#include <cstdio>
#include <unordered_map>

int main() {
    using namespace tls_model;
    constexpr uint32_t a = 0x80001000, b = 0x90001000, skeleton = 0x80300000;
    constexpr uint32_t first = 0x90100000, second = 0x80200000;
    std::unordered_map<uint32_t, uint32_t> words;
    auto bits = [](float f) { return std::bit_cast<uint32_t>(f); };
    auto seed = [&](uint32_t model, uint32_t base) {
        words[model+0x58] = base;
        words[model+0x3c] = skeleton;
        words[model+0x14] = bits(-4.25f);
        words[model+0x24] = bits(-0.f);
        words[model+0x34] = bits(27.5f);
    };
    auto load = [&](uint32_t p) { return words.at(p); };
    auto no_read = [](uint32_t) { assert(false && "unexpected guest read"); return 0u; };
    auto miss = [&](uint32_t base) { assert(!lookup(base, no_read).model); };

    // Both RAM banks must contain the entire model or the entire matrix.
    for (uint32_t end : {0x81800000u, 0x94000000u}) {
        remember(end-0x58, end-0x50, no_read);
        seed(a, end-44);
        remember(a, a+8, load);
        miss(end-44);
        ++frame;
        seed(end-0x5c, first);
        remember(end-0x5c, end-0x54, load);
        assert(lookup(first, load).model == end-0x5c);
        seed(a, end-48);
        remember(a, a+8, load);
        const auto tail = lookup(end-48, load);
        assert(tail.owns(end-48) && !tail.owns(end));
        ++frame;
    }
    for (uint32_t p : {0u, 0x7ffffffcu, a+2, 0x81800000u, 0x8ffffffcu, 0x94000000u, 0xfffffff8u}) {
        remember(p, p+8, no_read);
        seed(a, p);
        remember(a, a+8, load);
        miss(p);
    }
    for (uint32_t view : {0u, a, a+4, a+12, b+8}) remember(a, view, no_read);

    // Two actors share a skeleton. Sorting reverses their draw order.
    seed(a, first);
    seed(b, second);
    miss(first);
    remember(a, a+8, load);
    remember(a, a+8, load);
    remember(b, b+8, load);
    assert(lookup(second, load).model == b);
    const auto origin = lookup(first, load);
    assert(origin.model == a && origin.palette == first);
    assert(origin.position[0] == bits(-4.25f) && origin.position[1] == bits(-0.f) &&
           origin.position[2] == bits(27.5f));
    assert(origin.owns(first) && origin.owns(first+48) && origin.owns(first+4095*48));
    for (auto p : {first-48, first+2, first+4, first+4096*48, second}) assert(!origin.owns(p));
    assert(!Origin{}.owns(first));

    // Read the draw-time translation, but recheck both identity fields.
    words[a+0x58] = second;
    assert(!lookup(first, load).model);
    words[a+0x58] = first;
    words[a+0x3c] += 4;
    assert(!lookup(first, load).model);
    words[a+0x3c] = skeleton;
    for (auto offset : {0x14, 0x24, 0x34}) {
        auto& word = words.at(a+offset);
        for (float value : {NAN, INFINITY, -INFINITY, 1.e7f, -1.e7f}) {
            word = bits(value);
            assert(!lookup(first, load).model);
        }
        word = bits(std::nextafter(-1.e7f, 0.f));
        assert(lookup(first, load).position[(offset-0x14)/16] == word);
    }
    ++frame;
    miss(first);
    miss(second);

    // The same addresses can be reused by a different skeleton after
    // culling. A second visit must not reinstate this ambiguous identity.
    seed(a, first);
    remember(a, a+8, load);
    words[a+0x3c] = skeleton+4;
    remember(a, a+8, load);
    miss(first);
    remember(a, a+8, load);
    miss(first);
    ++frame;
    remember(a, a+8, load);
    const auto replacement = lookup(first, load);
    assert(replacement.model == a && replacement.skeleton == skeleton+4);

    // Sharing a scratch palette invalidates it for the rest of this frame.
    ++frame;
    seed(a, first);
    seed(b, first);
    remember(a, a+8, load);
    remember(b, b+8, load);
    remember(a, a+8, load);
    miss(first);
    ++frame;
    remember(b, b+8, load);
    assert(lookup(first, load).model == b);

    // Find a different, non-overlapping palette in the same direct-mapped slot.
    uint32_t other = first + 4096*48;
    while (other < 0x94000000 && &slot(other) != &slot(first)) other += 48;
    assert(Origin::valid(other, 48));
    miss(other);
    seed(b, other);
    remember(b, b+8, load);
    miss(first);
    miss(other);
    seed(b, first);
    remember(b, b+8, load);
    miss(first);
    ++frame;
    seed(a, other);
    remember(a, a+8, load);
    assert(lookup(other, load).model == a);
    miss(first);
    std::puts("PASS   Model palette identity, matrix bounds, translation, frame expiry, reuse and collisions");
}

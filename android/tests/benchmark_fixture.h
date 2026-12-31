#pragma once
// Only used by the host and x86 Android test targets.
#include "benchmark.h"
#include "benchmark_storage.h"
#include "gameplay_trace.h"
#include <cassert>

namespace fs = std::filesystem;
using namespace tls_bench;

struct Game {
    Route r;
    uint64_t now = 0;
    Game(FILE* out, bool fast) { r.setup(out, fast); }
    ~Game() { std::fclose(r.stream); }
    void step(Sample s) {
        now += 33'333'334;
        r.step(s, now);
        assert(r.pad.buttons == 0 || r.pad.buttons == Route::confirm);
        if (s.cinematic && !s.can_press) assert(!r.pad.buttons);
    }
    void start() {
        Sample menu{};
        menu.menu = menu.event = true;
        unsigned count = 0;
        for (unsigned j=0; j<125; ++j) { step(menu); count += r.pad.buttons != 0; }
        assert(count == 10 && r.phase == Seeking);
        Sample scene{};
        scene.event = scene.cinematic = true;
        scene.event_id = 133;
        for (unsigned i = 0; i < 95; ++i) {
            scene.eligible = i >= 40;
            step(scene);
            assert(!r.pad.buttons && r.phase == Seeking);
        }
        scene.can_press = true;
        step(scene);
        assert(!r.pad.buttons && r.phase == (r.fast ? Accelerating : Cinema));
    }
    void play(bool accept) {
        Sample scene{};
        scene.event_id = 133;
        scene.event = scene.cinematic = scene.eligible = scene.can_press = true;
        bool retried = false;
        for (unsigned t=0; t<(r.fast ? 65u : 180u); ++t) {
            scene.accelerated = accept && r.fast && t >= 39;
            step(scene);
            if (t == 0) assert(r.pad.buttons == (r.fast ? 16u : 0u));
            if (r.fast && t > 30 && t < 38 && !r.pad.buttons) retried = true;
            if (!r.fast) assert(!r.pad.buttons);
        }
        if (r.fast) assert(retried);
        scene.eligible = scene.accelerated = false;
        step(scene);
        assert(!r.pad.buttons);
        step({});
        assert(r.phase == Transition && !r.pad.buttons);
    }
    void resume() {
        Sample field{};
        field.normal = true;
        for (unsigned i=0; i<90; ++i) step(field);
        assert(r.phase == Transition); // no player
        field.player = true;
        field.actor = 100;
        for (unsigned i=0; i<61; ++i) step(field);
        assert(r.phase == Transition);
        field.mask = true;
        step(field);
        field.mask = false;
        for (unsigned i=0; i<75; ++i) step(field);
        if (r.fast && !r.confirmed) { assert(r.phase == Failed); return; }
        assert(r.phase == Gameplay);
        int camera = 0, walking = 0;
        for (int i=0; i<300; ++i) {
            field.x += r.pad.lx;
            field.z += r.pad.ly;
            step(field);
            camera += r.pad.rx != 0;
            walking += r.pad.ly != 0;
        }
        assert(r.phase == Done && r.moved && camera > 250 && walking > 50);
        step({});
        assert(!r.pad.buttons && !r.pad.ly && !r.pad.rx);
    }

    void panel(tls_trace::Ring* ring) const {
        // Simulated 60 Hz panel with one extra refresh in the transition.
        unsigned n = now / 16'666'667 + 3;
        assert(n < tls_trace::capacity);
        ring->header.last = n;
        for (unsigned i=1; i<=n; ++i) {
            auto& p = ring->pictures[i-1];
            p.id = i;
            p.game = (i+1)/2;
            p.enqueue = i*16'666'667ULL;
            p.begin = p.due = p.swap_begin = p.swap_end = p.enqueue + 5000;
            p.period = 16'666'667;
            p.target = p.display = p.enqueue + (i >= n-700 ? 3 : 2)*p.period;
            p.flags = tls_trace::Swapped | tls_trace::Scheduled | (i&1);
            p.segment = 1; p.width = 1920; p.height = 1344;
        }
    }
};

#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace tls_bench {
// Only the guest thread drives the route. The Activity polls progress without
// accessing game memory. One game process is used for exactly one pass.
enum Phase { Starting, Title, Seeking, Cinema, Accelerating, Transition, Gameplay, Done, Failed };
inline std::atomic<int> progress{Starting};
inline bool active = false;
struct Sample {
    bool menu = false, player = false, mask = false;
    uint32_t actor = 0;
    float x = 0, z = 0;
    uint32_t event_id = 0, title_state = 0;
    bool event = false, eligible = false, accelerated = false;
    bool normal = false, cinematic = false, can_press = false;
};
struct Pad { uint32_t buttons = 0; float lx = 0, ly = 0, rx = 0; };
struct Route {
    static constexpr unsigned confirm = 0x0010; // Classic A
    FILE* stream = nullptr;
    Phase phase = Starting;
    bool fast = false, pressed = false, confirmed = false, moved = false;
    unsigned ticks = 0, since = 0, streak = 0, held = 0, up = 0, actors = 0, sampled = 0;
    unsigned last_pulse = 0, last_actor = 0, last_menu = 0, first_actor = 0;
    float x = 0, z = 0;
    uint64_t stamp = 0, start_ns = 0;
    uint32_t scene = 0;
    Pad pad{};
    unsigned signals = 0, diagnostic_count = 0;

    // Bounded observations if a route stalls. Keep only control state and
    // game phase flags, never paths, button logs from a player, or images.
    void diagnostic(const Sample& s) {
        const unsigned bits = unsigned(s.menu) | (s.player << 1) | (s.mask << 2) |
                (s.event << 3) | (s.eligible << 4) | (s.accelerated << 5) |
                (s.normal << 6) | (s.cinematic << 7) | (s.can_press << 8) |
                ((s.title_state & 255) << 12);
        if (bits == signals || diagnostic_count == 512) return;
        signals = bits;
        ++diagnostic_count;
        char token[48];
        std::snprintf(token, sizeof token, "state_%05x_%08x", bits, s.event_id);
        note(token);
    }

    void note(const char* token) {
        if (std::fprintf(stream, "%llu %s\n", (unsigned long long)stamp, token) < 0 ||
            std::fflush(stream) != 0) phase = Failed;
    }
    void enter(Phase next, const char* token) {
        if (phase == Failed) return;
        since = ticks;
        streak = 0;
        phase = next;
        note(token);
    }
    void fail(const char* why) { pad = {}; enter(Failed, why); }
    void setup(FILE* out, bool accelerate) {
        stream = out;
        fast = accelerate;
        enter(Title, "boot");
    }
    void pulse(unsigned period) {
        if (ticks - last_pulse >= period) last_pulse = ticks;
        if (last_pulse && ticks - last_pulse < 5) pad.buttons = confirm;
    }
    void step(const Sample& s, uint64_t now) {
        stamp = now;
        pad = {};
        if (phase == Failed || phase == Done) return;
        ++ticks;
        if ((ticks % 15) == 1) diagnostic(s);
        if (s.player) last_actor = ticks;
        if (s.menu) last_menu = ticks;
        const bool actor = last_actor && ticks - last_actor <= 3;
        const bool field = s.normal && actor && !s.mask && !s.menu && !s.cinematic && !s.eligible;
        const bool scene_live = s.cinematic || (s.event && !field);
        const bool pressable = s.event && s.eligible && s.can_press;
        if (phase == Title || phase == Seeking) {
            // Advance a fresh profile, without a clock-based guess about how
            // long loading takes. Never send repeated confirms inside an event.
            if (phase == Title && (s.menu || field || s.cinematic))
                enter(Seeking, s.menu ? "title" : "world");
            if (pressable && phase == Seeking && !s.menu && ticks - last_menu > 6) {
                scene = s.event_id;
                char id[40];
                std::snprintf(id, sizeof id, "event_%08x", scene);
                note(id);
                start_ns = now;
                enter(fast ? Accelerating : Cinema, fast ? "fast_forward" : "cutscene");
                return; // neutral before the fresh A down edge
            }
            if (now > 180'000'000'000ULL) return fail(phase == Title ? "no_title" : "no_eligible_scene");
            if (!scene_live || (s.menu && !s.cinematic)) {
                pulse(field ? 100 : 53);
                if (field && !s.menu) pad.ly = .78f;
            }
            return;
        }
        // Leave margin for draining the fixed 16,384-picture trace.
        if (now - start_ns > 240'000'000'000ULL) return fail("scene_timeout");
        if (phase == Cinema || phase == Accelerating) {
            if (!fast && s.accelerated) return fail("unexpected_speed");
            if (fast && pressable) {
                // A new segment can reset the speed. Re-arm if a press was
                // ignored during a fade. No skip combination is ever emitted.
                if (up) --up;
                else if (held >= 30 && !s.accelerated) { held = 0; up = 3; }
                else {
                    pad.buttons = confirm;
                    if (!pressed) { note("a_down"); pressed = true; }
                    ++held;
                }
            } else { held = 0; up = 0; }
            if (fast && pressed && s.accelerated) {
                if (++sampled == 4) { confirmed = true; note("accelerated"); }
            }
            if (!scene_live) {
                pad = {};
                enter(Transition, "transition");
            }
            return;
        }
        if (phase == Transition) {
            // Stay neutral through the fade. A short gap between events
            // cannot count as gameplay. Resume A only for eligible segments.
            if (fast && pressable) {
                if (s.accelerated || (ticks - since) % 36 < 32) pad.buttons = confirm;
            }
            if (!field) streak = 0;
            else if (++streak >= 75) {
                if (fast && !confirmed) return fail("speed_unconfirmed");
                enter(Gameplay, "gameplay");
            }
            if (phase == Transition && ticks - since > 30 * 90) fail("no_field");
            return;
        }
        const unsigned t = ticks - since;
        if (scene_live || s.menu || s.mask) {
            if (t >= 100 && actors >= 80) enter(Done, "done");
            else fail("field_interrupted");
            return;
        }
        if (field) ++actors;
        if (s.player && s.actor && std::isfinite(s.x) && std::isfinite(s.z)) {
            if (!first_actor) { first_actor = s.actor; x = s.x; z = s.z; }
            if (first_actor == s.actor && !moved && (std::abs(s.x-x) > 1 || std::abs(s.z-z) > 1)) {
                moved = true;
                note("motion");
            }
        }
        if (t >= 300) {
            if (actors < 240) fail("field_lost");
            else enter(Done, "done");
            return;
        }
        if (!field) return;
        // Same game-update sequence in every pass. Turn and walk, then
        // reverse the camera sweep without advancing into another room.
        pad.rx = t < 75 ? .55f : t < 225 ? -.55f : .55f;
        pad.ly = t < 60 ? .62f : 0;
        pad.lx = t >= 75 && t < 150 ? .60f : t >= 150 && t < 225 ? -.60f : 0;
    }
};
inline Route route;
inline Sample sample;
inline bool begin(const char* path, bool fast) {
    auto* out = std::fopen(path, "wx");
    if (!out) return false;
    route.setup(out, fast);
    progress.store(route.phase);
    active = route.phase == Title;
    return active;
}
inline void tick(uint64_t now) {
    route.step(sample, now);
    sample = {};
    progress.store(route.phase, std::memory_order_relaxed);
}
} // namespace tls_bench

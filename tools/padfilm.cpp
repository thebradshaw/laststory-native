// The Last Story — an Xbox pad in the tutorials' films.
//
// The films of the first tutorials (movie/tt001 to tt008) have a Wii Remote and a Nunchuk painted in
// their lower right corner, the button to press lit. As each frame is decoded, a pad drawn here goes
// over them, with what the same button is on the Xbox pad lit at the same moments (times read off the
// films; a film is known by its number of frames).
#include "icons.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
constexpr int kW = 512, kH = 224;                    // the films
constexpr int kX0 = 328, kX1 = 484, kY0 = 94;        // the panel, down to the bottom edge: over all that was painted
constexpr int kPW = kX1 - kX0, kPH = kH - kY0;
constexpr float kAspect = 1.243f;                    // a pixel's width to its height, as the films are shown
constexpr int kU = 98, kV = 150;                     // the films' sepia

enum Press { Stick, A, B, R, L, ZL, Up, kPresses };   // (the Classic's; A and B as the pad's own names)
struct Shown { int from, to; };                      // the Remote or the Nunchuk is there
struct Lit { Press p; int from, to; };
struct Film { std::vector<int> frames; std::vector<Shown> shown; std::vector<Lit> lit; };
const Film films[] = {
    {{321}, {{16, 208}}, {{Stick, 36, 117}, {ZL, 159, 183}}},
    {{408}, {{41, 307}}, {{A, 49, 86}, {Stick, 114, 160}, {A, 122, 155}, {R, 189, 284}, {Stick, 228, 282}}},
    {{936}, {{53, 176}, {321, 440}, {536, 669}}, {{Stick, 68, 168}, {R, 328, 423}, {R, 532, 678}, {ZL, 573, 601}}},
    {{425}, {{45, 142}, {223, 320}}, {{Stick, 47, 147}, {A, 87, 137}, {R, 215, 325}, {Stick, 219, 319}, {A, 254, 302}}},
    {{475}, {{34, 96}, {324, 389}}, {{L, 44, 70}, {L, 330, 354}}},
    {{446, 447, 448, 449}, {{69, 149}, {311, 360}}, {{Stick, 75, 121}, {A, 91, 129}, {Stick, 312, 358}, {A, 333, 359}}},
    {{659}, {{247, 492}}, {{A, 250, 303}, {Stick, 368, 407}, {A, 439, 484}}},
    {{691}, {{95, 178}, {223, 482}}, {{Up, 101, 107}, {Up, 115, 121}, {Up, 128, 134}, {Up, 143, 149}, {Up, 157, 163}, {Up, 172, 178},
                                      {Stick, 276, 307}, {Stick, 352, 382}, {Stick, 445, 475}}},
    {{497}, {{10, 194}}, {{A, 88, 141}}},
};

float box(float x, float y, float cx, float cy, float hw, float hh, float r) {
    const float dx = std::fabs(x - cx) - hw + r, dy = std::fabs(y - cy) - hh + r;
    return std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - r;
}
float line(float x, float y, float ax, float ay, float bx, float by, float r) {
    const float dx = bx - ax, dy = by - ay, t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return std::hypot(x - ax - t * dx, y - ay - t * dy) - r;
}
float disc(float x, float y, float cx, float cy, float r) { return std::hypot(x - cx, y - cy) - r; }
float blend(float a, float b, float k) {             // the two shapes with a rounded joint
    const float h = std::max(k - std::fabs(a - b), 0.0f) / k;
    return std::min(a, b) - h * h * k / 4;
}

struct Picture {
    std::vector<float> cover, luma;                  // the panel with its pad, nothing pressed
    std::vector<float> lit[kPresses];                // how much each press lights a pixel
};
Picture draw() {
    Picture p;
    const size_t n = (size_t)kPW * kPH;
    p.cover.assign(n, 0);
    p.luma.assign(n, 0);
    for (auto& l : p.lit) l.assign(n, 0);
    constexpr int SS = 4;                            // samples each way
    const float face[4][2] = {{66, 1}, {83, -15}, {49, -15}, {66, -31}};      // A B X Y
    for (int py = 0; py < kPH; ++py)
        for (int px = 0; px < kPW; ++px) {
            const size_t at = (size_t)py * kPW + px;
            for (int s = 0; s < SS * SS; ++s) {
                const float wx = (px + (s % SS + 0.5f) / SS - kPW / 2.0f) * kAspect, wy = py + (s / SS + 0.5f) / SS;
                if (box(wx, wy, 0, 111, kPW * kAspect / 2 - 1, 110, 12) > 0) continue;    // the panel
                const float x = wx / 0.84f, y = (wy - 69) / 0.84f;                        // the pad
                p.cover[at] += 1;
                float l = 34;
                const float shoulder[2] = {line(x, y, -80, -41, -46, -47, 6), line(x, y, 80, -41, 46, -47, 6)};
                const float trigger[2] = {box(x, y, -66, -58, 14, 9, 6), box(x, y, 66, -58, 14, 9, 6)};
                float body = box(x, y, 0, -12, 90, 31, 28);
                body = blend(body, line(x, y, -78, 0, -92, 40, 17), 22);
                body = blend(body, line(x, y, 78, 0, 92, 40, 17), 22);
                for (float d : trigger) if (d < 0) l = d > -1.6f ? 60 : 176;
                for (float d : shoulder) if (d < 0) l = d > -1.6f ? 60 : 200;
                if (body < 1.6f) l = 60;
                if (body < 0) l = 226;
                auto part = [&](float d, float inside) { if (d < 0) l = d > -1.6f ? 70 : inside; };
                const float left = disc(x, y, -60, -18, 15), right = disc(x, y, 32, 14, 15);
                part(left, 150); part(right, 150);
                part(disc(x, y, -60, -18, 9), 120); part(disc(x, y, 32, 14, 9), 120);
                const float cross = std::min(box(x, y, -32, 14, 14, 5, 1.5f), box(x, y, -32, 14, 5, 14, 1.5f));
                part(cross, 150);
                for (const auto& f : face) part(disc(x, y, f[0], f[1], 7.5f), 150);
                part(disc(x, y, -14, -18, 3.5f), 150); part(disc(x, y, 14, -18, 3.5f), 150);
                part(disc(x, y, 0, -34, 6.5f), 190);
                p.luma[at] += l;
                auto light = [&](Press w, float d) { if (d < 0) p.lit[w][at] += 1; };
                light(Stick, std::fabs(left - 2) - 3);                   // a ring, as the films have it
                light(A, disc(x, y, face[0][0], face[0][1], 9.5f));
                light(B, disc(x, y, face[1][0], face[1][1], 9.5f));
                if (body > 1.6f) { light(L, shoulder[0] - 1); light(R, shoulder[1] - 1); }
                if (body > 1.6f && shoulder[0] > 0) light(ZL, trigger[0] - 1);
                light(Up, box(x, y, -32, 5, 6, 8, 1.5f));
            }
            if (p.cover[at] > 0) p.luma[at] /= p.cover[at];
            p.cover[at] /= SS * SS;
            for (auto& l : p.lit) l[at] /= SS * SS;
        }
    return p;
}
const Picture& picture() {
    static const Picture p = draw();
    return p;
}
float fade(int frame, int from, int to, int over) {    // 0 to 1 over the frames before, back over those after
    return std::clamp(1.0f - (float)std::max({from - frame, frame - to, 0}) / (over + 1), 0.0f, 1.0f);
}
}  // namespace

void padfilm_ready() { picture(); }

// A decoded frame: y w x h, u and v half as large, bytes in the GX's 8 x 4 tiles.
void padfilm_draw(int frames, int frame, int w, int h, uint8_t* y, uint8_t* u, uint8_t* v, bool a_is_right) {
    if (w != kW || h != kH) return;
    const Film* f = nullptr;
    for (const Film& k : films) if (std::find(k.frames.begin(), k.frames.end(), frames) != k.frames.end()) f = &k;
    if (!f) return;
    float shown = 0;                                 // whole while any of the painted ones fades in or out
    for (const Shown& s : f->shown) shown = std::max(shown, fade(frame, s.from - 12, s.to + 12, 5));
    if (shown <= 0) return;
    float press[kPresses] = {};
    for (const Lit& l : f->lit) {
        const Press p = l.p == A && a_is_right ? B : l.p;
        press[p] = std::max(press[p], fade(frame, l.from, l.to, 2));
    }
    const Picture& pic = picture();
    auto tile = [](int x, int y, int w) { return ((size_t)(y / 4) * (w / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8; };
    auto mix = [](uint8_t& to, float with, float k) { to = (uint8_t)std::lround(to + (with - to) * k); };
    for (int py = 0; py < kPH; ++py)
        for (int px = 0; px < kPW; ++px) {
            const size_t at = (size_t)py * kPW + px;
            const float cover = pic.cover[at] * shown;
            if (cover <= 0) continue;
            float lit = 0;
            for (int i = 0; i < kPresses; ++i) lit = std::max(lit, pic.lit[i][at] * press[i]);
            const int x = kX0 + px, yy = kY0 + py;
            mix(y[tile(x, yy, kW)], pic.luma[at] + (185 - pic.luma[at]) * lit, cover);
            if (x % 2 || yy % 2) continue;
            mix(u[tile(x / 2, yy / 2, kW / 2)], kU + (40 - kU) * lit, cover);        // lit: yellow
            mix(v[tile(x / 2, yy / 2, kW / 2)], kV + (160 - kV) * lit, cover);
        }
}

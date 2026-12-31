// The Last Story — an Xbox or a PlayStation pad in the tutorials' films.
//
// The films of the first tutorials (movie/tt001 to tt008) have a Wii Remote and a Nunchuk painted in
// their lower right corner, the button to press lit. As each frame is decoded, an Xbox pad (or a DualSense) goes in their
// place, with what the same button is on it lit at the same moments (times read off the films; a film is
// known by its number of frames). It is drawn the way the films draw the Remote: flat cream, thin pen
// lines, a soft shadow, and the lit button in a blurred color. What it leaves uncovered of the painted
// ones is filled from the film around it.
//
// The Xbox pad's shape is Kat21's, from controlleroverlays (GPL-3.0): tools/pad-art.py. The DualSense is
// drawn here from points of our own (draw_play), its proportions taken from a photo in the public domain:
// "DualSense Wireless Controller Cobalt Blue" by Sonson2, Wikimedia Commons, CC0.
#include "icons.h"
#include "pad_art.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {
constexpr int kW = 512, kH = 224;                    // the films
constexpr int kX0 = 324, kX1 = 476, kY0 = 92;        // what is worked on, down to the bottom edge
constexpr int kPW = kX1 - kX0, kPH = kH - kY0;
constexpr float kAspect = 1.243f;                    // a pixel's width to its height, as the films are shown
constexpr float kUnit = 11.95f;                      // the drawing's units to a pixel's height
constexpr float kMidX = 400, kTop = 105;             // where the drawing goes: its middle, and its unit row 262

enum Press { Stick, A, B, R, L, ZL, Up, kPresses };   // (the Classic's; A and B as the pad's own names)
struct Color { float y, u, v; };
// The films' own colors, but for A and B, which have the pad's (the Remote's A is blue, as the pad's X is).
const Color kLit[kPresses] = {{165, 50, 150}, {140, 85, 85}, {120, 100, 190}, {135, 85, 92}, {171, 65, 171}, {162, 72, 189}, {125, 100, 190}};
// On the DualSense the cross lights blue and the circle red, as the films light the Remote's A.
const Color kLitPlay[kPresses] = {{165, 50, 150}, {125, 175, 110}, {120, 100, 190}, {135, 85, 92}, {171, 65, 171}, {162, 72, 189}, {125, 100, 190}};
const Color kCream = {229, 99, 148};

enum Painted { Nunchuk = 1, NunchukRight = 2, Remote = 4, Both = Nunchuk | Remote };
struct Shown { int from, to, what; };
struct Lit { Press p; int from, to; };
struct Film { std::vector<int> frames; std::vector<Shown> shown; std::vector<Lit> lit; };
const Film films[] = {
    {{321}, {{16, 208, NunchukRight}}, {{Stick, 36, 117}, {ZL, 159, 183}}},
    {{408}, {{41, 307, Both}}, {{A, 49, 86}, {Stick, 114, 160}, {A, 122, 155}, {R, 189, 284}, {Stick, 228, 282}}},
    {{936}, {{53, 176, Nunchuk}, {321, 440, Remote}, {536, 669, Both}}, {{Stick, 68, 168}, {R, 328, 423}, {R, 532, 678}, {ZL, 573, 601}}},
    {{425}, {{45, 142, Both}, {223, 320, Both}}, {{Stick, 47, 147}, {A, 87, 137}, {R, 215, 325}, {Stick, 219, 319}, {A, 254, 302}}},
    {{475}, {{34, 96, NunchukRight}, {324, 389, NunchukRight}}, {{L, 44, 70}, {L, 330, 354}}},
    {{446, 447, 448, 449}, {{69, 149, Both}, {311, 360, Both}}, {{Stick, 75, 121}, {A, 91, 129}, {Stick, 312, 358}, {A, 333, 359}}},
    {{659}, {{247, 492, Both}}, {{A, 250, 303}, {Stick, 368, 407}, {A, 439, 484}}},
    {{691}, {{95, 178, Remote}, {223, 482, Nunchuk}}, {{Up, 101, 107}, {Up, 115, 121}, {Up, 128, 134}, {Up, 143, 149}, {Up, 157, 163}, {Up, 172, 178},
                                      {Stick, 276, 307}, {Stick, 352, 382}, {Stick, 445, 475}}},
    {{497}, {{10, 194, Both}}, {{A, 88, 141}}},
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
template <class Points> float outline(float x, float y, const Points& p, size_t N) {   // below 0 inside
    float d = 1e12f;
    bool in = false;
    for (size_t i = 0, j = N - 1; i < N; j = i++) {
        const float ax = x - p[j][0], ay = y - p[j][1], dx = (float)(p[i][0] - p[j][0]), dy = (float)(p[i][1] - p[j][1]);
        const float t = std::min(std::max((ax * dx + ay * dy) / (dx * dx + dy * dy), 0.0f), 1.0f);
        const float ex = ax - t * dx, ey = ay - t * dy;
        d = std::min(d, ex * ex + ey * ey);
        if ((p[i][1] > y) != (p[j][1] > y) &&
            x < (float)(p[j][0] - p[i][0]) * (y - p[i][1]) / (float)(p[j][1] - p[i][1]) + p[i][0]) in = !in;
    }
    return in ? -std::sqrt(d) : std::sqrt(d);
}
template <size_t N> float outline(float x, float y, const short (&p)[N][2]) { return outline(x, y, p, N); }
using Outline = std::vector<std::array<float, 2>>;
float outline(float x, float y, const Outline& p) { return outline(x, y, p, p.size()); }
// A smooth closed line through the points (Catmull-Rom), the left half given and the right half its mirror
// (the drawing is 1991 units wide, as Kat21's).
Outline smooth(std::initializer_list<std::array<float, 2>> left, bool mirror = true) {
    std::vector<std::array<float, 2>> p(left);
    if (mirror)
        for (size_t i = left.size() - 2; i >= 1; --i) p.push_back({1991 - p[i][0], p[i][1]});
    Outline o;
    const size_t n = p.size();
    for (size_t i = 0; i < n; ++i) {
        const auto &p0 = p[(i + n - 1) % n], &p1 = p[i], &p2 = p[(i + 1) % n], &p3 = p[(i + 2) % n];
        for (int s = 0; s < 8; ++s) {
            const float t = (float)s / 8;
            std::array<float, 2> q;
            for (int k = 0; k < 2; ++k)
                q[k] = 0.5f * (2 * p1[k] + (p2[k] - p0[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t * t +
                               (3 * p1[k] - p0[k] - 3 * p2[k] + p3[k]) * t * t * t);
            o.push_back(q);
        }
    }
    return o;
}
Outline flip(Outline o) { for (auto& q : o) q[0] = 1991 - q[0]; return o; }

float letter(float x, float y, const float (&at)[2], std::initializer_list<std::pair<float, float>> pen) {
    float d = 1e9f;
    for (auto p = pen.begin(), q = p + 1; q != pen.end(); p = q++)
        d = std::min(d, line(x, y, at[0] + p->first, at[1] + p->second, at[0] + q->first, at[1] + q->second, 7));
    return d;
}

struct Picture {
    std::vector<float> cover, luma, shadow;          // the pad with nothing pressed, and its shadow round it
    std::vector<float> lit[kPresses];                // how much each press lights a pixel
};
Picture draw_xbox() {
    Picture p;
    const size_t n = (size_t)kPW * kPH;
    for (auto* v : {&p.cover, &p.luma, &p.shadow}) v->assign(n, 0);
    for (auto& l : p.lit) l.assign(n, 0);
    constexpr int SS = 3;                            // samples each way
    const float face[4][2] = {{1503, 865}, {1644, 727}, {1373, 727}, {1503, 597}};    // A B X Y
    for (int py = 0; py < kPH; ++py)
        for (int px = 0; px < kPW; ++px) {
            const size_t at = (size_t)py * kPW + px;
            for (int s = 0; s < SS * SS; ++s) {
                const float x = (kX0 + px + (s % SS + 0.5f) / SS - kMidX) * kAspect * kUnit + 995.5f;
                const float y = (kY0 + py + (s / SS + 0.5f) / SS - kTop) * kUnit + 262;
                const float shell = outline(x, y, kPadShell);
                const float bumper[2] = {y < 700 ? outline(x, y, kPadBumperL) : 1000, y < 700 ? outline(x, y, kPadBumperR) : 1000};
                const float trigger[2] = {box(x, y, 488, 350, 100, 82, 45), box(x, y, 1503, 350, 100, 82, 45)};
                const float all = std::min({shell, bumper[0], bumper[1], trigger[0], trigger[1]});
                p.shadow[at] += std::clamp(1 - all / 55, 0.0f, 1.0f);
                // Back to front, each a cream shape with a pen line just inside its edge.
                float l = -1;
                auto shape = [&](float d, float pen, float wide) {
                    if (d < 0) l = kCream.y;
                    const float k = std::clamp((wide / 2 + 3 - std::fabs(d + wide / 2)) / 6, 0.0f, 1.0f);
                    if (l >= 0) l += (pen - l) * k;
                };
                shape(trigger[0], 95, 15); shape(trigger[1], 95, 15);
                shape(bumper[0], 95, 15); shape(bumper[1], 95, 15);
                shape(shell, 90, 15);
                const float left = disc(x, y, 488, 724, 150), right = disc(x, y, 1254, 1031, 150);
                shape(left, 135, 15); shape(right, 135, 15);
                shape(disc(x, y, 488, 724, 98), 110, 15); shape(disc(x, y, 1254, 1031, 98), 110, 15);
                shape(std::min(box(x, y, 741, 1048, 128, 46, 8), box(x, y, 741, 1048, 46, 128, 8)), 110, 15);
                for (const auto& f : face) shape(disc(x, y, f[0], f[1], 74), 130, 13);
                const float mark = std::min({
                    letter(x, y, face[0], {{-26, 36}, {0, -36}, {26, 36}}), letter(x, y, face[0], {{-16, 14}, {16, 14}}),
                    letter(x, y, face[1], {{-20, 36}, {-20, -36}, {8, -36}, {18, -18}, {8, 0}, {-20, 0}}),
                    letter(x, y, face[1], {{8, 0}, {22, 18}, {8, 36}, {-20, 36}}),
                    letter(x, y, face[2], {{-25, -36}, {25, 36}}), letter(x, y, face[2], {{25, -36}, {-25, 36}}),
                    letter(x, y, face[3], {{-25, -36}, {0, 2}, {25, -36}}), letter(x, y, face[3], {{0, 2}, {0, 36}})});
                if (mark < 0) l = 60;
                shape(disc(x, y, 855, 727, 38), 140, 14); shape(disc(x, y, 1140, 727, 38), 140, 14);
                shape(disc(x, y, 995, 508, 78), 130, 15);
                if (l >= 0) { p.cover[at] += 1; p.luma[at] += l; }
                // A press: a blurred spot of color, as in the films, and a ring for the stick.
                auto light = [&](Press w, float d) { p.lit[w][at] += std::clamp(0.5f - d / 36, 0.0f, 1.0f); };
                light(Stick, std::fabs(left - 6) - 22);
                light(A, disc(x, y, face[0][0], face[0][1], 88));
                light(B, disc(x, y, face[1][0], face[1][1], 88));
                if (shell > 0) { light(L, bumper[0] - 14); light(R, bumper[1] - 14); }
                if (shell > 0 && bumper[0] > 0) light(ZL, trigger[0] - 14);
                light(Up, box(x, y, 741, 970, 50, 56, 8));
            }
            if (p.cover[at] > 0) p.luma[at] /= p.cover[at];
            p.cover[at] /= SS * SS;
            p.shadow[at] *= 0.45f / (SS * SS);
            for (auto& l : p.lit) l[at] /= SS * SS;
        }
    return p;
}

// The DualSense, in the same pen and cream, seen from above as the Xbox pad is: the shell with its long grips,
// L2 behind L1 at each shoulder, the touchpad between Create and Options, the four separate arrows, the two
// sticks side by side below, and the cross, circle, square and triangle.
Picture draw_play() {
    Picture p;
    const size_t n = (size_t)kPW * kPH;
    for (auto* v : {&p.cover, &p.luma, &p.shadow}) v->assign(n, 0);
    for (auto& l : p.lit) l.assign(n, 0);
    const Outline shell = smooth({{995, 452}, {800, 446}, {620, 430}, {470, 404}, {330, 420}, {230, 480}, {160, 600}, {105, 760}, {62, 950},
                                  {36, 1150}, {30, 1340}, {52, 1480}, {110, 1565}, {200, 1598}, {290, 1580}, {352, 1520}, {400, 1420},
                                  {460, 1290}, {540, 1185}, {650, 1135}, {800, 1112}, {995, 1108}});
    const Outline l1 = smooth({{250, 440}, {300, 372}, {420, 350}, {560, 360}, {640, 392}, {600, 430}, {420, 412}, {300, 440}}, false), r1 = flip(l1);
    const Outline pad = smooth({{640, 452}, {995, 462}, {1351, 452}, {1335, 640}, {1290, 790}, {995, 806}, {700, 790}, {656, 640}}, false);
    constexpr int SS = 3;
    const float face[4][2] = {{1551, 858}, {1669, 740}, {1433, 740}, {1551, 622}};    // cross, circle, square, triangle
    const float stick[2][2] = {{735, 985}, {1256, 985}};
    constexpr float dx = 440, dy = 740;              // the arrows' middle
    for (int py = 0; py < kPH; ++py)
        for (int px = 0; px < kPW; ++px) {
            const size_t at = (size_t)py * kPW + px;
            for (int s = 0; s < SS * SS; ++s) {
                const float x = (kX0 + px + (s % SS + 0.5f) / SS - kMidX) * kAspect * kUnit + 995.5f;
                const float y = (kY0 + py + (s / SS + 0.5f) / SS - kTop) * kUnit + 262;
                const float body = outline(x, y, shell);
                const float bumper[2] = {y < 600 ? outline(x, y, l1) : 1000, y < 600 ? outline(x, y, r1) : 1000};
                const float trigger[2] = {box(x, y, 400, 330, 105, 70, 45), box(x, y, 1591, 330, 105, 70, 45)};
                const float all = std::min({body, bumper[0], bumper[1], trigger[0], trigger[1]});
                p.shadow[at] += std::clamp(1 - all / 55, 0.0f, 1.0f);
                float l = -1;
                auto shape = [&](float d, float pen, float wide) {
                    if (d < 0) l = kCream.y;
                    const float k = std::clamp((wide / 2 + 3 - std::fabs(d + wide / 2)) / 6, 0.0f, 1.0f);
                    if (l >= 0) l += (pen - l) * k;
                };
                shape(trigger[0], 95, 15); shape(trigger[1], 95, 15);
                shape(bumper[0], 95, 15); shape(bumper[1], 95, 15);
                shape(body, 90, 15);
                shape(outline(x, y, pad), 120, 14);
                float sticks[2];
                for (int i = 0; i < 2; ++i) {
                    shape(sticks[i] = disc(x, y, stick[i][0], stick[i][1], 120), 135, 15);
                    shape(disc(x, y, stick[i][0], stick[i][1], 80), 110, 15);
                }
                // the four arrows, apart
                const float arrow[4] = {box(x, y, dx, dy - 92, 46, 52, 12), box(x, y, dx, dy + 92, 46, 52, 12),
                                        box(x, y, dx - 92, dy, 52, 46, 12), box(x, y, dx + 92, dy, 52, 46, 12)};
                for (float a : arrow) shape(a, 115, 13);
                for (const auto& f : face) shape(disc(x, y, f[0], f[1], 64), 130, 13);
                const float mark = std::min({
                    std::min(line(x, y, face[0][0] - 26, face[0][1] - 26, face[0][0] + 26, face[0][1] + 26, 7),
                             line(x, y, face[0][0] + 26, face[0][1] - 26, face[0][0] - 26, face[0][1] + 26, 7)),
                    std::fabs(disc(x, y, face[1][0], face[1][1], 28)) - 7,
                    std::fabs(box(x, y, face[2][0], face[2][1], 25, 25, 2)) - 7,
                    std::min({line(x, y, face[3][0], face[3][1] - 30, face[3][0] + 29, face[3][1] + 20, 7),
                              line(x, y, face[3][0] + 29, face[3][1] + 20, face[3][0] - 29, face[3][1] + 20, 7),
                              line(x, y, face[3][0] - 29, face[3][1] + 20, face[3][0], face[3][1] - 30, 7)})});
                if (mark < 0) l = 60;
                shape(box(x, y, 565, 470, 16, 38, 14), 140, 12); shape(box(x, y, 1426, 470, 16, 38, 14), 140, 12);   // Create, Options
                shape(box(x, y, 995, 990, 40, 30, 28), 130, 13);                                                     // the PS button
                if (l >= 0) { p.cover[at] += 1; p.luma[at] += l; }
                auto light = [&](Press w, float d) { p.lit[w][at] += std::clamp(0.5f - d / 36, 0.0f, 1.0f); };
                light(Stick, std::fabs(sticks[0] - 6) - 22);
                light(A, disc(x, y, face[0][0], face[0][1], 78));
                light(B, disc(x, y, face[1][0], face[1][1], 78));
                if (body > 0) { light(L, bumper[0] - 14); light(R, bumper[1] - 14); }
                if (body > 0 && bumper[0] > 0) light(ZL, trigger[0] - 14);
                light(Up, box(x, y, dx, dy - 92, 54, 60, 12));
            }
            if (p.cover[at] > 0) p.luma[at] /= p.cover[at];
            p.cover[at] /= SS * SS;
            p.shadow[at] *= 0.45f / (SS * SS);
            for (auto& l : p.lit) l[at] /= SS * SS;
        }
    return p;
}

// The painted ones' places, in the films' pixels, with their shadows and the ring round the stick.
bool painted(int what, float x, float y) {
    auto nunchuk = [&](float x) {
        return line(x, y, 366, 154, 381, 124, 13) < 0 || line(x, y, 380, 122, 401, 122, 12) < 0 ||
               line(x, y, 395, 140, 402, 122, 12) < 0 || disc(x, y, 387.5f, 111, 21) < 0 ||
               line(x, y, 353, 158, 344, 178, 6) < 0 || line(x, y, 344, 178, 339, 200, 5) < 0 || line(x, y, 339, 200, 338, 230, 5) < 0;
    };
    return ((what & Nunchuk) && nunchuk(x)) || ((what & NunchukRight) && nunchuk(x - 36)) ||
           ((what & Remote) && (box(x, y, 446, 166, 22, 63, 8) < 0 || disc(x, y, 463, 140, 13) < 0));
}
struct Hole {                                        // a pixel to fill, from the nearest film left, right, up and down
    int at;
    int from[4];
    float part[4];
};
struct Fill { std::vector<Hole> y, c; };             // the brightness, and the half as large colors
Fill holes(int what, const Picture& pic) {
    auto tile = [](int x, int y, int w) { return ((y / 4) * (w / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8; };
    Fill f;
    for (int half = 0; half < 2; ++half) {
        const int s = half + 1, w = kW / s, h = kH / s;
        auto in = [&](int x, int y) { return painted(what, (x + 0.5f) * s, (y + 0.5f) * s); };
        for (int y = kY0 / s; y < h; ++y)
            for (int x = kX0 / s - 4; x < kX1 / s + 4; ++x) {
                if (!in(x, y)) continue;
                const int px = x * s - kX0, py = y * s - kY0;
                if (px >= 0 && py >= 0 && px < kPW - 1 && py < kPH - 1 &&
                    std::min(pic.cover[(size_t)py * kPW + px], pic.cover[(size_t)(py + s - 1) * kPW + px + s - 1]) >= 1) continue;
                Hole o{tile(x, y, w), {}, {}};
                float sum = 0;
                const int way[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
                for (int i = 0; i < 4; ++i) {
                    int k = 1, nx = x, ny = y;
                    do { nx = x + way[i][0] * k; ny = y + way[i][1] * k; ++k; }
                    while (nx > 0 && nx < w && ny > 0 && ny < h && in(nx, ny));
                    if (ny >= h || nx >= w) continue;
                    o.from[i] = tile(nx, ny, w);
                    sum += o.part[i] = 1.0f / (float)((k - 1) * (k - 1));
                }
                for (float& q : o.part) q /= sum;
                (half ? f.c : f.y).push_back(o);
            }
    }
    return f;
}
struct Ready {
    Picture pic;
    Fill fill[8];
    explicit Ready(bool play) : pic(play ? draw_play() : draw_xbox()) {
        for (int w : {(int)Nunchuk, (int)NunchukRight, (int)Remote, (int)Both}) fill[w] = holes(w, pic);
    }
};
const Ready& ready(bool play) {
    if (play) { static const Ready r(true); return r; }
    static const Ready r(false);
    return r;
}
float fade(int frame, int from, int to, int over) {    // 0 to 1 over the frames before, back over those after
    return std::clamp(1.0f - (float)std::max({from - frame, frame - to, 0}) / (over + 1), 0.0f, 1.0f);
}
}  // namespace

void padfilm_ready(bool play) { ready(play); }

// A decoded frame: y w x h, u and v half as large, bytes in the GX's 8 x 4 tiles.
void padfilm_draw(int frames, int frame, int w, int h, uint8_t* y, uint8_t* u, uint8_t* v, bool a_is_right, bool play) {
    if (w != kW || h != kH) return;
    const Film* f = nullptr;
    for (const Film& k : films) if (std::find(k.frames.begin(), k.frames.end(), frames) != k.frames.end()) f = &k;
    if (!f) return;
    float shown = 0;                                 // whole while any of the painted ones fades in or out
    int what = 0;
    for (const Shown& s : f->shown) {
        const float k = fade(frame, s.from - 12, s.to + 12, 5);
        if (k > shown) { shown = k; what = s.what; }
    }
    if (shown <= 0) return;
    float press[kPresses] = {};
    for (const Lit& l : f->lit) {
        const Press p = l.p == A && a_is_right ? B : l.p;
        press[p] = std::max(press[p], fade(frame, l.from, l.to, 2));
    }
    auto mix = [](uint8_t& to, float with, float k) { to = (uint8_t)std::lround(to + (with - to) * k); };
    auto fill = [&](const std::vector<Hole>& holes, uint8_t* p) {      // (only reads what is not a hole)
        for (const Hole& o : holes) {
            float is = 0;
            for (int i = 0; i < 4; ++i) is += o.part[i] * p[o.from[i]];
            mix(p[o.at], is, shown);
        }
    };
    const Ready& r = ready(play);
    const Color* lit = play ? kLitPlay : kLit;
    fill(r.fill[what].y, y);
    fill(r.fill[what].c, u);
    fill(r.fill[what].c, v);
    const Picture& pic = r.pic;
    auto tile = [](int x, int y, int w) { return ((size_t)(y / 4) * (w / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8; };
    for (int py = 0; py < kPH; ++py)
        for (int px = 0; px < kPW; ++px) {
            const size_t at = (size_t)py * kPW + px;
            if (pic.shadow[at] <= 0) continue;
            const float cover = pic.cover[at] * shown;
            const int x = kX0 + px, yy = kY0 + py;
            const bool colors = x % 2 == 0 && yy % 2 == 0;
            uint8_t &py8 = y[tile(x, yy, kW)], &pu = u[tile(x / 2, yy / 2, kW / 2)], &pv = v[tile(x / 2, yy / 2, kW / 2)];
            mix(py8, 16, pic.shadow[at] * shown);
            mix(py8, pic.luma[at], cover);
            if (colors) { mix(pu, kCream.u, cover); mix(pv, kCream.v, cover); }
            for (int i = 0; i < kPresses; ++i) {
                const float k = pic.lit[i][at] * press[i] * shown * 0.85f;
                if (k <= 0) continue;
                mix(py8, lit[i].y * (0.45f + 0.55f * pic.luma[at] / kCream.y * cover + 0.55f * (1 - cover)), k);
                if (colors) { mix(pu, lit[i].u, k); mix(pv, lit[i].v, k); }
            }
        }
}

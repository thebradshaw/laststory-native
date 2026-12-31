// The Last Story — Xbox and PlayStation button icons.
//
// The game's button pictures are cells of a few sheets, letters in rings. As a sheet is uploaded
// (gx_set_tex_filter) its Classic Controller cells are drawn again here with what the same button is
// called on an Xbox pad, or the mark it has on a PlayStation (DualSense) pad: larger, so they stay sharp
// at 4K, from strokes of our own, in the game's own white on black and black on white. The sheets are
// known by their bytes' hash; nothing of the game's art is in this file.
#include "icons.h"
#include "rt.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>
#include <string_view>
#include <vector>

namespace {
struct P { float x, y; };
using Stroke = std::vector<P>;                       // a line through its points
struct Glyph { float w; std::vector<Stroke> s; };    // the capital height is 1, y down

void arc(Stroke& s, float cx, float cy, float rx, float ry, float from = -0.5f, float to = 0.5f) {   // (in half turns, y down)
    const int n = std::max(4, (int)std::lround(std::fabs(to - from) * 32));   // the right half of an ellipse, top to bottom
    for (int i = 0; i <= n; ++i) {
        const float a = (float)M_PI * (from + (to - from) * (float)i / (float)n);
        s.push_back({cx + rx * std::cos(a), cy + ry * std::sin(a)});
    }
}
Glyph glyph(char c) {
    switch (c) {
    case 'A': return {0.84f, {{{0, 1}, {0.42f, 0}, {0.84f, 1}}, {{0.15f, 0.65f}, {0.69f, 0.65f}}}};
    case 'B': {
        Stroke up{{0, 0}}, low{{0, 0.47f}};
        arc(up, 0.30f, 0.235f, 0.25f, 0.235f);
        up.push_back({0, 0.47f});
        arc(low, 0.33f, 0.735f, 0.29f, 0.265f);
        low.push_back({0, 1});
        return {0.62f, {{{0, 0}, {0, 1}}, up, low}};
    }
    case 'L': return {0.52f, {{{0, 0}, {0, 1}, {0.52f, 1}}}};
    case 'R': {
        Stroke bowl{{0, 0}};
        arc(bowl, 0.31f, 0.27f, 0.27f, 0.27f);
        bowl.push_back({0, 0.54f});
        return {0.62f, {{{0, 0}, {0, 1}}, bowl, {{0.30f, 0.54f}, {0.62f, 1}}}};
    }
    case 'T': return {0.68f, {{{0, 0}, {0.68f, 0}}, {{0.34f, 0}, {0.34f, 1}}}};
    case 'X': return {0.74f, {{{0, 0}, {0.74f, 1}}, {{0.74f, 0}, {0, 1}}}};
    case 'Y': return {0.76f, {{{0, 0}, {0.38f, 0.5f}, {0.76f, 0}}, {{0.38f, 0.5f}, {0.38f, 1}}}};
    case 'M': return {1.0f, {{{0, 0.15f}, {1, 0.15f}}, {{0, 0.5f}, {1, 0.5f}}, {{0, 0.85f}, {1, 0.85f}}}};   // Menu: three lines
    case 'V': return {1.0f, {{{0.36f, 0.34f}, {1, 0.34f}, {1, 0.94f}, {0.36f, 0.94f}, {0.36f, 0.34f}},     // View: two windows
                             {{0.18f, 0.66f}, {0, 0.66f}, {0, 0.06f}, {0.64f, 0.06f}, {0.64f, 0.16f}}}};
    case '1': return {0.40f, {{{0.04f, 0.22f}, {0.32f, 0}, {0.32f, 1}}}};
    case '2': {
        Stroke s;
        arc(s, 0.29f, 0.29f, 0.28f, 0.28f, 1, 2.2f);
        s.push_back({0, 1});
        s.push_back({0.62f, 1});
        return {0.62f, {s}};
    }
    // the PlayStation's marks, a little smaller than a capital and as wide as high
    case 'c': return {0.92f, {{{0.04f, 0.04f}, {0.88f, 0.96f}}, {{0.88f, 0.04f}, {0.04f, 0.96f}}}};      // cross
    case 'o': {                                                                                      // circle
        Stroke s;
        arc(s, 0.5f, 0.5f, 0.48f, 0.48f, 0, 2);
        return {1.0f, {s}};
    }
    case 's': return {0.92f, {{{0.03f, 0.04f}, {0.89f, 0.04f}, {0.89f, 0.96f}, {0.03f, 0.96f}, {0.03f, 0.04f}}}};   // square
    case 't': return {1.10f, {{{0.55f, 0}, {1.09f, 0.94f}, {0.01f, 0.94f}, {0.55f, 0}}}};             // triangle
    case 'C': return {0.90f, {{{0.45f, 0}, {0.45f, 0.62f}}, {{0.04f, 0.24f}, {0.26f, 0.80f}}, {{0.86f, 0.24f}, {0.64f, 0.80f}}}};   // Create: three rays
    }
    return {0, {}};
}

float seg_dist2(P p, P a, P b) {
    const float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
    const float t = l > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l, 0.0f, 1.0f) : 0;
    const float ex = p.x - a.x - t * dx, ey = p.y - a.y - t * dy;
    return ex * ex + ey * ey;
}

struct Sheet {
    int w, h;                                        // of the enlarged picture
    std::vector<uint8_t> px;
    // text centred on (cx, cy), its capitals high, its lines thick, all in the enlarged picture's pixels
    void write(const char* text, float cx, float cy, float high, float thick, uint8_t level) {
        std::vector<Stroke> all;
        float x = 0;
        const float gap = 0.17f + thick / high;
        for (const char* c = text; *c; ++c) {
            const Glyph g = glyph(*c);
            for (Stroke s : g.s) {
                for (P& p : s) p.x += x;
                all.push_back(std::move(s));
            }
            x += g.w + gap;
        }
        x -= gap;
        for (Stroke& s : all)
            for (P& p : s) p = {cx + (p.x - x / 2) * high, cy + (p.y - 0.5f) * high};
        const float r = thick / 2;
        const int x0 = std::max(0, (int)(cx - x / 2 * high - thick)), x1 = std::min(w - 1, (int)(cx + x / 2 * high + thick) + 1);
        const int y0 = std::max(0, (int)(cy - high / 2 - thick)), y1 = std::min(h - 1, (int)(cy + high / 2 + thick) + 1);
        for (int py = y0; py <= y1; ++py)
            for (int pxl = x0; pxl <= x1; ++pxl) {
                float d = 1e9f;
                for (const Stroke& s : all)
                    for (size_t i = 0; i + 1 < s.size(); ++i) d = std::min(d, seg_dist2({pxl + 0.5f, py + 0.5f}, s[i], s[i + 1]));
                if (d > (r + 0.5f) * (r + 0.5f)) continue;
                const float a = std::clamp(r - std::sqrt(d) + 0.5f, 0.0f, 1.0f);
                uint8_t* q = &px[((size_t)py * w + pxl) * 4];
                for (int i = 0; i < 3 && a > 0; ++i) q[i] = (uint8_t)std::lround(q[i] + (level - q[i]) * a);
            }
    }
    void disc(float cx, float cy, float r, float bottom, uint8_t level) {      // (cut off at bottom)
        for (int y = std::max(0, (int)(cy - r)); y < std::min(h, (int)std::min(cy + r, bottom)); ++y)
            for (int x = std::max(0, (int)(cx - r)); x < std::min(w, (int)(cx + r)); ++x)
                if (std::hypot(x + 0.5f - cx, y + 0.5f - cy) < r) std::memset(&px[((size_t)y * w + x) * 4], level, 3);
    }
    // A shoulder button seen from the front, x0 to x1 and y0 to y1: a trigger is tall and a bumper wide, and the top
    // corner on the pad's outer side is the round one. White with a dark edge, on black.
    void shoulder(bool trigger, bool left, float x0, float y0, float x1, float y1, float edge, uint8_t in, uint8_t rim) {
        const float hw = (x1 - x0) / 2, hh = (y1 - y0) / 2, cx = x0 + hw, cy = y0 + hh;
        const float outer = trigger ? hw * 1.25f : hh * 1.15f, inner = trigger ? hw * 0.42f : hh * 0.42f, low = trigger ? hw * 0.28f : hh * 0.42f;
        const int m = (int)edge + 2;
        for (int y = std::max(0, (int)y0 - m); y < std::min(h, (int)y1 + m); ++y)
            for (int x = std::max(0, (int)x0 - m); x < std::min(w, (int)x1 + m); ++x) {
                const float px_ = x + 0.5f - cx, py_ = y + 0.5f - cy;
                const float r = py_ > 0 ? low : (px_ < 0) == left ? outer : inner;
                // (the corners' radii may meet past the middle: each corner has its own quarter)
                float d;
                if (px_ * (left ? -1 : 1) > hw - outer && py_ < outer - hh)
                    d = std::hypot(px_ * (left ? -1 : 1) - (hw - outer), py_ + hh - outer) - outer;
                else {
                    const float qx = std::abs(px_) - hw + (r == outer ? 0 : r), qy = std::abs(py_) - hh + (r == outer ? 0 : r);
                    d = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - (r == outer ? 0 : r);
                }
                const float a = std::clamp(0.5f - d, 0.0f, 1.0f), k = std::clamp(0.5f - (d + edge), 0.0f, 1.0f);
                if (a <= 0) continue;
                uint8_t* q = &px[((size_t)y * w + x) * 4];
                for (int i = 0; i < 3; ++i) q[i] = (uint8_t)std::lround((rim + (in - rim) * k) * a);
            }
    }
    void fill(float x0, float y0, float x1, float y1, uint8_t level) {
        for (int y = std::max(0, (int)y0); y < std::min(h, (int)y1); ++y)
            for (int x = std::max(0, (int)x0); x < std::min(w, (int)x1); ++x) std::memset(&px[((size_t)y * w + x) * 4], level, 3);
    }
};

// The picture k times as large (Catmull-Rom).
Sheet enlarge(int w, int h, const uint8_t* src, int k) {
    Sheet s{w * k, h * k, std::vector<uint8_t>((size_t)w * k * h * k * 4)};
    std::vector<float> wt(4 * (size_t)k);
    std::vector<int> first(k);
    for (int i = 0; i < k; ++i) {
        const float at = (i + 0.5f) / k - 0.5f, f = std::floor(at), t = at - f;
        first[i] = (int)f - 1;
        wt[4 * i] = ((-0.5f * t + 1) * t - 0.5f) * t;
        wt[4 * i + 1] = (1.5f * t - 2.5f) * t * t + 1;
        wt[4 * i + 2] = ((-1.5f * t + 2) * t + 0.5f) * t;
        wt[4 * i + 3] = (0.5f * t - 0.5f) * t * t;
    }
    std::vector<float> row((size_t)s.w * h * 4);
    // (in strips, by a few threads: the game waits for the picture)
    auto strips = [](int n, auto&& f) {
        const int t = std::clamp((int)std::thread::hardware_concurrency(), 1, 8);
        std::vector<std::thread> more;
        for (int i = 1; i < t; ++i) more.emplace_back([&f, n, t, i] { f(n * i / t, n * (i + 1) / t); });
        f(0, n / t);
        for (std::thread& m : more) m.join();
    };
    strips(h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y)
        for (int x = 0; x < s.w; ++x)
            for (int c = 0; c < 4; ++c) {
                float v = 0;
                for (int j = 0; j < 4; ++j) v += wt[4 * (x % k) + j] * src[((size_t)y * w + std::clamp(x / k + first[x % k] + j, 0, w - 1)) * 4 + c];
                row[((size_t)y * s.w + x) * 4 + c] = v;
            }
    });
    strips(s.h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
        const float* in[4];
        for (int j = 0; j < 4; ++j) in[j] = &row[(size_t)std::clamp(y / k + first[y % k] + j, 0, h - 1) * s.w * 4];
        const float *t = &wt[4 * (y % k)], *a = in[0], *b = in[1], *c = in[2], *d = in[3];
        uint8_t* to = &s.px[(size_t)y * s.w * 4];
        for (size_t x = 0; x < (size_t)s.w * 4; ++x)
            to[x] = (uint8_t)std::clamp(t[0] * a[x] + t[1] * b[x] + t[2] * c[x] + t[3] * d[x] + 0.5f, 0.0f, 255.0f);
    }
    });
    return s;
}

Icons mode = Icons::Original;
bool shoot_r = false;                                // R and ZR shoot the crossbow, A looks closer

bool play() { return mode == Icons::PlayLabel || mode == Icons::PlayPosition; }
// The Classic's buttons by the letters on it, as they are named on the Xbox pad (config/keys-confirm-*.txt),
// or, for a PlayStation pad, the same place's mark: c, o, s, t the cross, circle, square and triangle, M the
// Options button's three lines, C the Create button's rays.
const char* xbox(char classic) {
    const bool swap = mode == Icons::XboxPosition || mode == Icons::PlayPosition;
    if (play()) switch (classic) {
        case 'a': return swap ? "o" : "c";
        case 'b': return swap ? "c" : "o";
        case 'x': return "t";
        case 'y': return "s";
        case 'L': return "L1";
        case 'R': return "R1";
        case 'l': return "L2";
        case 'r': return "R2";
        case '+': return "M";
        case '-': return "C";
        }
    switch (classic) {
    case 'a': return swap ? "B" : "A";
    case 'b': return swap ? "A" : "B";
    case 'x': return "Y";
    case 'y': return "X";
    case 'L': return "LB";
    case 'R': return "RB";
    case 'l': return "LT";                           // ZL
    case 'r': return "RT";                           // ZR
    case '+': return "M";
    case '-': return "V";
    }
    return "";
}
// LB, RB, LT, RT, L1, R1, L2, R2: shoulder buttons, with a shape of their own; a trigger the second row
bool shoulder(const char* t) { return t[0] && t[1] && (t[0] == 'L' || t[0] == 'R'); }
bool trigger(const char* t) { return t[1] == 'T' || t[1] == '2'; }
bool mark(const char* t) { return t[0] && !t[1] && std::string_view("MVcostC").find(t[0]) != std::string_view::npos; }

// The Wii Remote's and Nunchuk's buttons as the Classic's, as the game's own table of button marks
// pairs them (8073CE90: two pictures for each mark).
char classic(char remote) {
    switch (remote) {
    case 'A': return 'a';
    case 'B': return 'R';
    case 'C': return 'L';
    case 'Z': return 'l';
    }
    return remote;
}

const uint64_t kPrompts = 0xA1C81C5888FF7DF6ull, kTutorial = 0x6B87E1E34CF9554Full;
constexpr int K = 4, kP = 8;                         // (the prompts' sheet finer: its shapes fill a third of a cell)

// ui_font_con (128 x 128, 4 x 4 cells): white on black, the ring around it a picture of its own
const struct { int col, row; char c; } kPromptCells[] = {{0, 0, 'A'}, {1, 0, 'B'}, {3, 0, 'Z'}, {0, 1, 'C'}, {2, 0, '-'}, {1, 1, 'b'}, {2, 1, '+'},
                                                         {0, 2, 'a'}, {1, 2, 'r'}, {2, 2, 'y'}, {3, 2, 'l'}, {0, 3, 'L'}, {1, 3, 'R'}, {2, 3, 'x'}};
// The left trigger's and bumper's shapes in the sheet's two empty cells, line and body of each side by side
// (in the original's pixels): x, y, width, height.
constexpr float kTriggerAt[2][4] = {{97.5f, 40, 13, 14.5f}, {113.5f, 40, 13, 14.5f}}, kBumperAt[2][4] = {{99, 98, 26, 13.5f}, {99, 113.5f, 26, 13.5f}};

Sheet prompts(const uint8_t* src, uint32_t variant) {
    Sheet s = enlarge(128, 128, src, kP);
    const float cell = 32 * kP;
    auto put = [&](int col, int row, const char* t) {
        s.fill(col * cell, row * cell, (col + 1) * cell, (row + 1) * cell, 0);
        const bool two = t[0] && t[1], sign = mark(t);
        s.write(t, (col + 0.5f) * cell, (row + 0.5f) * cell, cell * (two ? 0.45f : sign ? 0.50f : 0.66f), cell * (two ? 0.10f : sign ? 0.085f : 0.125f), 255);
    };
    if (mode != Icons::Original) {
        for (const auto& a : kPromptCells) put(a.col, a.row, xbox(classic(a.c)));
        if (variant == kIconsAiming) { put(0, 0, xbox('r')); put(0, 2, xbox('r')); }
        for (int body = 0; body < 2; ++body)
            for (int trigger = 0; trigger < 2; ++trigger) {
                const float* q = (trigger ? kTriggerAt : kBumperAt)[body];
                // the line white around an empty middle, the body white all over
                s.shoulder(trigger, true, q[0] * kP, q[1] * kP, (q[0] + q[2]) * kP, (q[1] + q[3]) * kP, body ? 0 : 1.1f * kP, body ? 255 : 0, 255);
            }
    } else if (variant == kIconsAiming) {            // the game's own ZR where its A and a are
        for (int to : {0, 2})
            for (int y = 0; y < (int)cell; ++y)
                std::memcpy(&s.px[((size_t)(to * cell + y) * s.w) * 4], &s.px[((size_t)(2 * cell + y) * s.w + (size_t)cell) * 4], (size_t)cell * 4);
    }
    return s;
}

// icon_tutorial_c (256 x 256, 4 x 4 cells): black on white buttons with a dark edge
Sheet tutorial(const uint8_t* src) {
    Sheet s = enlarge(256, 256, src, K);
    // where each button's letters go, in the sheet's pixels: its middle, what is white around them (a
    // disc, cut off at the bottom on the triggers; on the shoulders its middle part) and their height
    static const struct { char c; float x, y, disc_y, r, bottom, high; } at[] = {
        {'a', 32, 32, 32, 22, 64, 28}, {'b', 96, 32, 32, 22, 64, 28}, {'x', 160, 32, 32, 22, 64, 28}, {'y', 224, 32, 32, 22, 64, 28},
        {'L', 32, 96, 0, 0, 0, 20}, {'R', 96, 96, 0, 0, 0, 20}, {'l', 32 + 128, 101.5f, 102.5f, 23, 113, 16}, {'r', 32 + 192, 101.5f, 102.5f, 23, 113, 16},
        {'A', 32, 160, 160, 22, 256, 28}, {'B', 96, 160, 0, 0, 0, 17}, {'C', 160, 160, 160, 16, 256, 17}, {'Z', 224, 160, 0, 0, 0, 19},
        {'+', 160, 224, 224, 22, 256, 20}, {'-', 224, 224, 224, 22, 256, 20}};
    for (const auto& a : at) {
        if (const char* t = xbox(classic(a.c)); shoulder(t)) {      // LB, RB, LT, RT: a shape of their own
            const float x = std::floor(a.x / 64) * 64 + 32, y = std::floor(a.y / 64) * 64 + 32;
            const bool trigger = ::trigger(t), left = t[0] == 'L';
            s.fill((x - 32) * K, (y - 32) * K, (x + 32) * K, (y + 32) * K, 0);
            if (trigger) s.shoulder(true, left, (x - 24) * K, (y - 27) * K, (x + 24) * K, (y + 25) * K, 3.2f * K, 255, 60);
            else s.shoulder(false, left, (x - 29) * K, (y - 17) * K, (x + 29) * K, (y + 17) * K, 3.2f * K, 255, 60);
            s.write(t, (x + (left ? 1 : -1)) * K, (y + (trigger ? 4 : 1)) * K, (trigger ? 17 : 18) * K, 3.4f * K, 24);
            continue;
        }
        if (a.r > 0) s.disc(a.x * K, a.disc_y * K, a.r * K, a.bottom * K, 255);
        else s.fill((a.x - 17) * K, (a.y - 18) * K, (a.x + 17) * K, (a.y + 15) * K, 255);
        const char* t = xbox(classic(a.c));
        if (mark(t) && *t != 'M' && *t != 'V' && a.high > 24) s.write(t, a.x * K, a.y * K, 23 * K, 3.4f * K, 24);   // (the face buttons' marks)
        else s.write(t, a.x * K, a.y * K, a.high * K, (t[1] ? 3.2f : 3.9f) * K, 24);
    }
    return s;
}

const std::vector<uint8_t>* own_picture(uint64_t hash, uint32_t variant, int w, int h, const uint8_t* rgba, int& k) {
    const bool p = hash == kPrompts && w == 128 && h == 128, t = hash == kTutorial && w == 256 && h == 256;
    if (!p && !t) return nullptr;
    k = !rgba ? -1 : p ? kP : K;
    if (!rgba) return nullptr;                       // (only asked whether there is one)
    if (mode == Icons::Original && (t || !variant)) return nullptr;
    static std::map<uint64_t, Sheet> made;           // (asked for under the graphics lock)
    // The sheet for aiming ahead, as soon as the ordinary one is asked for (it took the game 0.2 s in the middle of
    // a fight, on a player's PC)
    struct Ahead { std::thread at_work; Sheet sheet; };
    static Ahead& aiming = *new Ahead;               // (never taken down: it may be at work as the game closes)
    auto [it, fresh] = made.try_emplace(hash ^ (p ? variant : 0));
    if (fresh) {
        if (p && variant == kIconsAiming && aiming.at_work.joinable()) { aiming.at_work.join(); it->second = std::move(aiming.sheet); }
        else it->second = p ? prompts(rgba, variant) : tutorial(rgba);
        if (p && !variant && !aiming.at_work.joinable())
            aiming.at_work = std::thread([src = std::vector<uint8_t>(rgba, rgba + 128 * 128 * 4)] { aiming.sheet = prompts(src.data(), kIconsAiming); });
    }
    return &it->second.px;
}
}  // namespace

bool icons_shape(int col, int row, IconShape& s, uint32_t variant) {
    if (mode == Icons::Original) return false;
    const char* t = "";
    for (const auto& a : kPromptCells) if (a.col == col && a.row == row) t = xbox(classic(a.c));
    if (variant == kIconsAiming && col == 0 && (row == 0 || row == 2)) t = xbox('r');
    if (!shoulder(t)) return false;
    s.trigger = trigger(t);
    s.left = t[0] == 'L';
    s.high = s.trigger ? 0.08f : 0.02f;
    s.wide = s.trigger ? 0.92f : 1.28f;
    s.tall = s.trigger ? 0.92f * 14.5f / 13 : 1.28f * 13.5f / 26;
    for (int body = 0; body < 2; ++body) {
        const float* q = (s.trigger ? kTriggerAt : kBumperAt)[body];
        float* to = body ? s.body : s.line;
        const float m = 0.25f;                       // (a little of the empty edge, for the filter)
        to[0] = (q[0] - m) / 128, to[1] = (q[1] - m) / 128, to[2] = (q[0] + q[2] + m) / 128, to[3] = (q[1] + q[3] + m) / 128;
    }
    return true;
}

bool icons_text(uint32_t id, std::u16string& t) {
    const std::u16string was = t;
    auto swap = [&](std::u16string_view a, std::u16string_view b) {
        for (size_t i = 0; (i = t.find(a, i)) != t.npos; i += b.size()) t.replace(i, a.size(), b);
    };
    if (mode != Icons::Original) {
        // the first tutorials (mv_tt*) tell the Remote's button, then after an empty line the
        // Classic's: only the first part, with the Classic's marks, which show the Xbox names
        if (id >= 8000000 && id < 8001000) {
            if (size_t i = std::min(t.find(u"\n\n"), t.find(u"\r\n\r\n")); i != t.npos) {
                t.resize(i);
                swap(u"$MBa", u"$MBca");
                swap(u"$MBb", u"$MBcr");
                swap(u"$MBz", u"$MBczl");
                for (size_t j = 0; (j = t.find(u"$MBc", j)) != t.npos; j += 4)   // ($MBc starts the marks just made too)
                    if (j + 4 == t.size() || std::u16string_view(u"abxylrz").find(t[j + 4]) == std::u16string_view::npos) t.insert(j + 4, u"l");
            }
            swap(u"+Control\r\nPad to", u"D-pad\r\nto");
            swap(u"+Control\nPad to", u"D-pad\nto");
            swap(u"la cruz de control", u"la cruceta");
            swap(u"sulla pulsantiera +", u"sulla croce direzionale");
            swap(u"\u5341\u5B57\u30DC\u30BF\u30F3", u"\u65B9\u5411\u30D1\u30C3\u30C9");     // 十字ボタン: 方向パッド
        }
        // (German and Italian keep the English name, as the game does)
        swap(u"Control Stick", u"Left Stick");
        swap(u"Stick directionnel", u"Stick gauche");
        swap(u"palanca de control", u"palanca izquierda");
        swap(u"\u30B3\u30F3\u30C8\u30ED\u30FC\u30EB\u30B9\u30C6\u30A3\u30C3\u30AF", u"\u5DE6\u30B9\u30C6\u30A3\u30C3\u30AF");  // コントロールスティック: 左スティック
        // The pad's name: never longer than the game's own, whose place it takes. The third is the other pad's, which a
        // save state taken with that one's pictures holds.
        struct Pad { const char16_t *wii, *xbox, *play; };
        static const Pad pads[] = {
            {u"Classic Controller", u"Xbox Controller", u"DualSense"},
            {u"Manette classique", u"Manette Xbox", u"Manette DualSense"},
            {u"manette classique", u"manette Xbox", u"manette DualSense"},
            {u"Controller tradizionale", u"Controller Xbox", u"Controller DualSense"},
            {u"Mando cl\u00E1sico", u"Mando Xbox", u"DualSense"},
            {u"mando cl\u00E1sico", u"mando Xbox", u"DualSense"},
            {u"\u30AF\u30E9\u30B7\u30C3\u30AF\u30B3\u30F3\u30C8\u30ED\u30FC\u30E9", u"Xbox\u30B3\u30F3\u30C8\u30ED\u30FC\u30E9", u"DualSense"},  // クラシックコントローラ
        };
        for (const Pad& p : pads) {
            swap(p.wii, play() ? p.play : p.xbox);
            if (play()) swap(p.xbox, p.play);
            else if (std::u16string_view(p.play) != u"DualSense") swap(p.play, p.xbox);
        }
        if (!play()) swap(u"DualSense", u"Xbox pad");       // (which language's it was can't be told any more)
    }
    // aiming: Z seeks, A shoots, B (the Classic's R) zooms
    if (id == 8006201 && shoot_r) {
        const size_t a = t.find(u"$TBa"), b = t.find(u"$TBb");
        if (a < b && b != t.npos) {
            std::swap(t[a + 3], t[b + 3]);
            // the prompt says RT: so does this where there is room (R shoots as well)
            if (mode != Icons::Original && t.find(u"Enter Seek Mode") != t.npos) {
                swap(u"Enter Seek Mode", u"Seek Mode");
                swap(u"$TBb", u"$TBczr");
            }
        }
    }
    if (t.size() > was.size()) t = was;              // (written back where it was)
    return t != was;
}

Icons icons_mode(const char* e) {
    if (!e) return Icons::Original;
    switch (*e) {
    case 'a': return Icons::XboxLabel;
    case 'b': return Icons::XboxPosition;
    case 'p': return Icons::PlayLabel;
    case 'q': return Icons::PlayPosition;
    }
    return Icons::Original;
}

void icons_install(Icons m, bool r) {
    mode = m;
    shoot_r = r;
    gx_set_tex_filter(own_picture);
}

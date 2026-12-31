// The Last Story — the exit menu that Home (and Esc) opens: wiikit opens it, holds the game and steers it
// (video.h, MenuPainter); this draws it, after the game's own dialogue boxes (the main menu's Quit, a save's
// Load): a dark box with a thin pale edge and the flourish at its lower right corner, the question in white,
// and under it the two choices, the lit one on a blue bar.
// Letters in Questrial, Japanese in Noto Sans JP (both cut down to the glyphs needed: docs/exit-menu.md says
// how). Both SIL Open Font License, setup/fonts.
#include "video.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../setup/stb_truetype.h"

#ifdef _WIN32
#define SECTION ".section .rdata,\"dr\"\n"
#else
#define SECTION ".section .rodata\n"
#endif
__asm__(SECTION
        ".globl menu_font_latin\n"
        ".balign 16\nmenu_font_latin: .incbin \"" MENU_FONT_LATIN "\"\n"
        ".globl menu_font_jp\n"
        ".balign 16\nmenu_font_jp: .incbin \"" MENU_FONT_JP "\"\n"
        ".text\n");
extern "C" const unsigned char menu_font_latin[], menu_font_jp[];

namespace {

// The lines in the game's six languages (its order: ja en de fr es it).
struct Words { const char *ask, *stay, *leave; };
const Words kWords[6] = {
    {"デスクトップに戻りますか？", "つづける", "ゲームを終了"},
    {"Return to your desktop?", "Continue", "Exit Game"},
    {"Zurück zum Desktop?", "Weiterspielen", "Spiel beenden"},
    {"Voulez-vous retourner au bureau ?", "Continuer", "Quitter le jeu"},
    {"¿Deseas volver al escritorio?", "Continuar", "Salir del juego"},
    {"Vuoi tornare al desktop?", "Continua", "Esci dal gioco"},
};

std::vector<uint32_t> codepoints(const char* s) {
    std::vector<uint32_t> out;
    for (const unsigned char* p = (const unsigned char*)s; *p;) {
        uint32_t c = *p++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3F >> more;
        while (more-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
        out.push_back(c);
    }
    return out;
}

struct Canvas {
    int w, h;
    std::vector<float> px;                                // RGBA, colours times their alpha
    Canvas(int w_, int h_) : w(w_), h(h_), px((size_t)w_ * h_ * 4, 0.0f) {}
    void over(int x, int y, const float rgb[3], float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        float* o = &px[((size_t)y * w + x) * 4];
        a = std::min(a, 1.0f);
        for (int j = 0; j < 3; ++j) o[j] = rgb[j] * a + o[j] * (1 - a);
        o[3] = a + o[3] * (1 - a);
    }
};

struct Fonts {
    stbtt_fontinfo latin, jp;
    bool ok = false;
    Fonts() { ok = stbtt_InitFont(&latin, menu_font_latin, 0) && stbtt_InitFont(&jp, menu_font_jp, 0); }
    const stbtt_fontinfo& for_cp(uint32_t c) const {
        return stbtt_FindGlyphIndex(&latin, (int)c) || !stbtt_FindGlyphIndex(&jp, (int)c) ? latin : jp;
    }
};
const Fonts& fonts() { static const Fonts f; return f; }

// Width of a line at `size` pixels to the em.
float measure(const std::vector<uint32_t>& t, float size) {
    float x = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        const stbtt_fontinfo& f = fonts().for_cp(t[i]);
        const float k = stbtt_ScaleForMappingEmToPixels(&f, size);
        int adv, left;
        stbtt_GetCodepointHMetrics(&f, (int)t[i], &adv, &left);
        x += k * (float)adv;
        if (i + 1 < t.size() && &fonts().for_cp(t[i + 1]) == &f) x += k * (float)stbtt_GetCodepointKernAdvance(&f, (int)t[i], (int)t[i + 1]);
    }
    return x;
}

// A line with its middle at (cx, its letters' middle at my); returns its width.
float text(Canvas& cv, const std::vector<uint32_t>& t, float size, float cx, float my, const float rgb[3], float alpha, float spread = 0) {
    const float wide = measure(t, size) + spread * (float)(t.size() ? t.size() - 1 : 0);
    float x = cx - wide / 2;
    for (size_t i = 0; i < t.size(); ++i) {
        const stbtt_fontinfo& f = fonts().for_cp(t[i]);
        const float k = stbtt_ScaleForMappingEmToPixels(&f, size);
        int x0, y0, x1, y1;
        stbtt_GetFontBoundingBox(&f, &x0, &y0, &x1, &y1);
        int capital = 0;                                   // the letters' middle: half the height of an H (or of the em, for kana)
        if (&f == &fonts().latin) { int a, b, c, d; if (stbtt_GetCodepointBox(&f, 'H', &a, &b, &c, &d)) capital = d; }
        const float base = my + (capital ? k * (float)capital / 2 : size * 0.38f);
        int gw, gh, ox, oy;
        const float fx = x - std::floor(x);
        if (unsigned char* g = stbtt_GetCodepointBitmapSubpixel(&f, k, k, fx, 0, (int)t[i], &gw, &gh, &ox, &oy)) {
            for (int r = 0; r < gh; ++r)
                for (int c = 0; c < gw; ++c)
                    cv.over((int)std::floor(x) + ox + c, (int)std::lround(base) + oy + r, rgb, alpha * (float)g[r * gw + c] / 255);
            stbtt_FreeBitmap(g, nullptr);
        }
        int adv, left;
        stbtt_GetCodepointHMetrics(&f, (int)t[i], &adv, &left);
        x += k * (float)adv + spread;
        if (i + 1 < t.size() && &fonts().for_cp(t[i + 1]) == &f) x += k * (float)stbtt_GetCodepointKernAdvance(&f, (int)t[i], (int)t[i + 1]);
    }
    return wide;
}

float smooth(float e0, float e1, float x) { const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f); return t * t * (3 - 2 * t); }

const float kWhite[3] = {0.97f, 0.97f, 0.97f};
const float kShadow[3] = {0.0f, 0.0f, 0.0f};
const float kEdge[3] = {0.80f, 0.80f, 0.82f};
const float kFill[3] = {0.20f, 0.20f, 0.21f};
const float kBarTop[3] = {0.30f, 0.43f, 0.72f}, kBarLow[3] = {0.17f, 0.27f, 0.55f}, kBarEdge[3] = {0.55f, 0.66f, 0.92f};

// A filled box, its corners rounded by r (edges smoothed).
void box(Canvas& cv, float x0, float y0, float x1, float y1, float r, const float top[3], const float low[3], float alpha) {
    for (int y = (int)std::floor(y0); y < (int)std::ceil(y1); ++y)
        for (int x = (int)std::floor(x0); x < (int)std::ceil(x1); ++x) {
            const float px = (float)x + 0.5f, py = (float)y + 0.5f;
            const float qx = std::max({x0 + r - px, px - (x1 - r), 0.0f}), qy = std::max({y0 + r - py, py - (y1 - r), 0.0f});
            const float d = std::hypot(qx, qy) - r;                    // < 0 inside
            const float a = std::clamp(0.5f - d, 0.0f, 1.0f) * std::clamp(px - x0 + 0.5f, 0.0f, 1.0f) * std::clamp(x1 - px + 0.5f, 0.0f, 1.0f)
                          * std::clamp(py - y0 + 0.5f, 0.0f, 1.0f) * std::clamp(y1 - py + 0.5f, 0.0f, 1.0f);
            const float t = std::clamp((py - y0) / std::max(1.0f, y1 - y0), 0.0f, 1.0f);
            const float c[3] = {top[0] + (low[0] - top[0]) * t, top[1] + (low[1] - top[1]) * t, top[2] + (low[2] - top[2]) * t};
            cv.over(x, y, c, alpha * a);
        }
}
// Its outline only, `w` thick.
void frame(Canvas& cv, float x0, float y0, float x1, float y1, float w, const float rgb[3], float alpha) {
    box(cv, x0, y0, x1, y0 + w, 0, rgb, rgb, alpha);
    box(cv, x0, y1 - w, x1, y1, 0, rgb, rgb, alpha);
    box(cv, x0, y0 + w, x0 + w, y1 - w, 0, rgb, rgb, alpha);
    box(cv, x1 - w, y0 + w, x1, y1 - w, 0, rgb, rgb, alpha);
}

// A stroke along points, its width going from one to the next (round ends, smoothed).
void stroke(Canvas& cv, const std::vector<std::array<float, 3>>& pts, const float rgb[3], float alpha) {
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (const auto& p : pts) { minx = std::min(minx, p[0] - p[2]); maxx = std::max(maxx, p[0] + p[2]); miny = std::min(miny, p[1] - p[2]); maxy = std::max(maxy, p[1] + p[2]); }
    for (int y = (int)std::floor(miny) - 1; y <= (int)std::ceil(maxy) + 1; ++y)
        for (int x = (int)std::floor(minx) - 1; x <= (int)std::ceil(maxx) + 1; ++x) {
            const float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float best = 0;
            for (size_t i = 0; i + 1 < pts.size(); ++i) {
                const float ax = pts[i][0], ay = pts[i][1], bx = pts[i + 1][0], by = pts[i + 1][1];
                const float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
                const float t = l2 > 0 ? std::clamp(((px - ax) * vx + (py - ay) * vy) / l2, 0.0f, 1.0f) : 0.0f;
                const float d = std::hypot(px - ax - vx * t, py - ay - vy * t), half = (pts[i][2] + (pts[i + 1][2] - pts[i][2]) * t) / 2;
                best = std::max(best, std::clamp(half - d + 0.5f, 0.0f, 1.0f));
            }
            cv.over(x, y, rgb, alpha * best);
        }
}

// The flourish at the box's lower right: a line that comes in under the box from the left, rises to its corner
// and curls back in a little hook. (x1, y1): the corner; s: pixels for one at 720 lines.
void flourish(Canvas& cv, float x1, float y1, float s) {
    static const float k[][3] = {       // from the corner, in pixels at 720 lines: x, y, width
        {-235, 17, 0.6f}, {-170, 11, 1.8f}, {-100, 7.5f, 2.6f}, {-40, 6, 2.8f}, {-12, 9, 2.5f}, {4, 11, 2.2f},
        {14, 6, 2.6f}, {17, -3, 2.4f}, {13, -12, 2.0f}, {6, -18, 1.4f}, {2, -21, 0.7f},
    };
    std::vector<std::array<float, 3>> raw;
    for (const auto& p : k) raw.push_back({x1 + p[0] * s, y1 + p[1] * s, p[2] * s});
    // (smoothed: Catmull-Rom between them)
    std::vector<std::array<float, 3>> pts;
    for (size_t i = 0; i + 1 < raw.size(); ++i) {
        const auto& a = raw[i ? i - 1 : 0];
        const auto& b = raw[i];
        const auto& c = raw[i + 1];
        const auto& d = raw[std::min(i + 2, raw.size() - 1)];
        for (int j = 0; j < 8; ++j) {
            const float t = (float)j / 8, t2 = t * t, t3 = t2 * t;
            std::array<float, 3> q;
            for (int m = 0; m < 3; ++m)
                q[m] = 0.5f * (2 * b[m] + (-a[m] + c[m]) * t + (2 * a[m] - 5 * b[m] + 4 * c[m] - d[m]) * t2 + (-a[m] + 3 * b[m] - 3 * c[m] + d[m]) * t3);
            pts.push_back(q);
        }
    }
    pts.push_back(raw.back());
    stroke(cv, pts, kEdge, 0.95f);
}

// A line with a faint shadow under it, its middle at cx.
void line(Canvas& cv, const std::vector<uint32_t>& t, float size, float cx, float my, float alpha) {
    const float o = std::max(1.0f, size / 20), spread = size * 0.07f;   // (spaced out and bolder, as the game's letters)
    text(cv, t, size, cx + o, my + o, kShadow, 0.55f * alpha, spread);
    for (float d : {-0.5f, 0.0f, 0.5f}) text(cv, t, size, cx + d * o, my, kWhite, alpha, spread);
}
float line_width(const std::vector<uint32_t>& t, float size) { return measure(t, size) + size * 0.07f * (float)(t.size() ? t.size() - 1 : 0); }

}  // namespace

// icons: TLS_ICONS (unused here: the game's own dialogues name no buttons).
void exitmenu_paint(int choice, int ww, int wh, MenuPicture& out, int language, const char* icons) {
    (void)icons;
    if (!fonts().ok || ww <= 0 || wh <= 0) return;
    const Words& w = kWords[language >= 0 && language < 6 ? language : 1];
    const float H = (float)std::min(wh, ww * 9 / 16), s = H / 720;   // (a tall window: as for its width)
    const float size = 25 * s, pitch = 30 * s;
    const auto ask = codepoints(w.ask);
    const auto names = std::array<std::vector<uint32_t>, 2>{codepoints(w.stay), codepoints(w.leave)};
    const float bw = std::max(752 * s, line_width(ask, size) + 80 * s), bh = 21 * s + 2 * pitch + 21 * s + 10 * s;
    const float mx = 24 * s, mtop = 4 * s, mlow = 24 * s;          // room for the flourish and the shadow
    const int pw = (int)std::ceil(bw + 2 * mx), ph = (int)std::ceil(bh + mtop + mlow);
    Canvas cv(pw, ph);
    const float x0 = mx, y0 = mtop, x1 = mx + bw, y1 = mtop + bh;
    box(cv, x0 + 3 * s, y0 + 4 * s, x1 + 3 * s, y1 + 4 * s, 2 * s, kShadow, kShadow, 0.30f);    // its shadow
    box(cv, x0, y0, x1, y1, 0, kFill, kFill, 0.9f);
    const float e = std::max(1.0f, 2 * s);
    frame(cv, x0, y0, x1, y1, e, kEdge, 0.95f);
    frame(cv, x0 + e, y0 + e, x1 - e, y1 - e, std::max(1.0f, s), kShadow, 0.5f);
    flourish(cv, x1, y1, s);
    const float cx = (x0 + x1) / 2;
    line(cv, ask, size, cx, y0 + 21 * s, 1.0f);
    for (int i = 0; i < 2; ++i) {
        const float cy = y0 + 21 * s + 10 * s + pitch * (float)(i + 1);
        const float tw = line_width(names[i], size);
        if (i == choice) {
            const float hx = tw / 2 + 5 * s, hy = 12 * s;
            box(cv, cx - hx, cy - hy, cx + hx, cy + hy, 1.5f * s, kBarTop, kBarLow, 0.95f);
            frame(cv, cx - hx, cy - hy, cx + hx, cy + hy, std::max(1.0f, s), kBarEdge, 0.9f);
        }
        line(cv, names[i], size, cx, cy, i == choice ? 1.0f : 0.92f);
        const float bx = std::max(tw + 40 * s, 200 * s);             // (the mouse: a wider strip than the letters)
        out.at[i][0] = (int)(cx - bx / 2); out.at[i][1] = (int)(cy - pitch / 2); out.at[i][2] = (int)bx; out.at[i][3] = (int)pitch;
    }
    out.w = pw; out.h = ph;
    out.rgba.resize((size_t)pw * ph * 4);
    for (size_t i = 0; i < out.rgba.size(); ++i) out.rgba[i] = (uint8_t)std::lround(255 * std::clamp(cv.px[i], 0.0f, 1.0f));
}

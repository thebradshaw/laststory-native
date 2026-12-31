// The Last Story — the exit menu that Home (and Esc) opens: wiikit opens it, holds the game and steers it
// (video.h, MenuPainter); this draws it, after the game's own Options screen: a panel in a metal frame with the
// title on its dark head and a blue line under it, the question on a blue band, the two choices on the marble below
// (the lit one on a dark blue bar, as the Options' chosen setting), and the buttons to take and to go back
// under it, as the game shows its prompts.
// Title in Cormorant SC, the rest in Questrial, Japanese in Noto Sans JP (the last two cut down to the glyphs
// needed: docs/exit-menu.md says how). All SIL Open Font License, setup/fonts.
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
#define SYM(n) #n
#elif defined(__APPLE__)
#define SECTION ".section __TEXT,__const\n"
#define SYM(n) "_" #n                                  /* (Mach-O's names have an underscore in front) */
#else
#define SECTION ".section .rodata\n"
#define SYM(n) #n
#endif
__asm__(SECTION
        ".globl " SYM(menu_font_latin) "\n"
        ".balign 16\n" SYM(menu_font_latin) ": .incbin \"" MENU_FONT_LATIN "\"\n"
        ".globl " SYM(menu_font_title) "\n"
        ".balign 16\n" SYM(menu_font_title) ": .incbin \"" MENU_FONT_TITLE "\"\n"
        ".globl " SYM(menu_font_jp) "\n"
        ".balign 16\n" SYM(menu_font_jp) ": .incbin \"" MENU_FONT_JP "\"\n"
        ".text\n");
extern "C" const unsigned char menu_font_latin[], menu_font_title[], menu_font_jp[];

namespace {

// The lines in the game's six languages (its order: ja en de fr es it).
struct Words { const char *title, *ask, *stay, *leave, *take, *back; };
const Words kWords[6] = {
    {"終了", "デスクトップに戻りますか？", "つづける", "ゲームを終了", "決定", "戻る"},
    {"Quit", "Return to your desktop?", "Continue", "Exit Game", "Select", "Back"},
    {"Beenden", "Zurück zum Desktop?", "Weiterspielen", "Spiel beenden", "Auswählen", "Zurück"},
    {"Quitter", "Retourner au bureau ?", "Continuer", "Quitter le jeu", "Valider", "Retour"},
    {"Salir", "¿Volver al escritorio?", "Continuar", "Salir del juego", "Aceptar", "Volver"},
    {"Esci", "Tornare al desktop?", "Continua", "Esci dal gioco", "Conferma", "Indietro"},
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
    stbtt_fontinfo latin, title, jp;
    bool ok = false;
    Fonts() { ok = stbtt_InitFont(&latin, menu_font_latin, 0) && stbtt_InitFont(&title, menu_font_title, 0) && stbtt_InitFont(&jp, menu_font_jp, 0); }
};
const Fonts& fonts() { static const Fonts f; return f; }
bool g_title_face = false;                           // (text and measure in the title's letters)
const stbtt_fontinfo& for_cp(uint32_t c) {
    const stbtt_fontinfo& want = g_title_face ? fonts().title : fonts().latin;
    return stbtt_FindGlyphIndex(&want, (int)c) || !stbtt_FindGlyphIndex(&fonts().jp, (int)c) ? want : fonts().jp;
}

// Width of a line at `size` pixels to the em, its letters `spread` apart besides.
float measure(const std::vector<uint32_t>& t, float size, float spread = 0) {
    float x = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        const stbtt_fontinfo& f = for_cp(t[i]);
        const float k = stbtt_ScaleForMappingEmToPixels(&f, size);
        int adv, left;
        stbtt_GetCodepointHMetrics(&f, (int)t[i], &adv, &left);
        x += k * (float)adv + (i + 1 < t.size() ? spread : 0);
        if (i + 1 < t.size() && &for_cp(t[i + 1]) == &f) x += k * (float)stbtt_GetCodepointKernAdvance(&f, (int)t[i], (int)t[i + 1]);
    }
    return x;
}

// A line with its middle at (cx, its letters' middle at my); returns its width.
float text(Canvas& cv, const std::vector<uint32_t>& t, float size, float cx, float my, const float rgb[3], float alpha, float spread = 0) {
    const float wide = measure(t, size, spread);
    float x = cx - wide / 2;
    for (size_t i = 0; i < t.size(); ++i) {
        const stbtt_fontinfo& f = for_cp(t[i]);
        const float k = stbtt_ScaleForMappingEmToPixels(&f, size);
        int x0, y0, x1, y1;
        stbtt_GetFontBoundingBox(&f, &x0, &y0, &x1, &y1);
        int capital = 0;                                   // the letters' middle: half the height of an H (or of the em, for kana)
        if (&f != &fonts().jp) { int a, b, c, d; if (stbtt_GetCodepointBox(&f, 'H', &a, &b, &c, &d)) capital = d; }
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
        if (i + 1 < t.size() && &for_cp(t[i + 1]) == &f) x += k * (float)stbtt_GetCodepointKernAdvance(&f, (int)t[i], (int)t[i + 1]);
    }
    return wide;
}


// The colours of the Options screen.
const float kWhite[3] = {0.97f, 0.97f, 0.98f};
const float kBlack[3] = {0.0f, 0.0f, 0.0f};
const float kInk[3] = {0.16f, 0.16f, 0.18f};                   // the marble's letters
const float kMetalTop[3] = {0.36f, 0.36f, 0.38f}, kMetalLow[3] = {0.20f, 0.20f, 0.22f};
const float kHeadTop[3] = {0.29f, 0.29f, 0.31f}, kHeadLow[3] = {0.17f, 0.17f, 0.18f};
const float kBevel[3] = {0.62f, 0.62f, 0.65f};
const float kBandTop[3] = {0.33f, 0.43f, 0.63f}, kBandLow[3] = {0.26f, 0.35f, 0.55f};
const float kLine[3] = {0.60f, 0.68f, 0.95f};                 // the title's blue line
const float kBarTop[3] = {0.20f, 0.28f, 0.45f}, kBarLow[3] = {0.15f, 0.22f, 0.38f}, kBarEdge[3] = {0.55f, 0.70f, 0.95f};

// A filled box, its corners rounded by r (edges smoothed).
void box(Canvas& cv, float x0, float y0, float x1, float y1, float r, const float top[3], const float low[3], float alpha) {
    for (int y = (int)std::floor(y0); y < (int)std::ceil(y1); ++y)
        for (int x = (int)std::floor(x0); x < (int)std::ceil(x1); ++x) {
            const float px = (float)x + 0.5f, py = (float)y + 0.5f;
            const float qx = std::fabs(px - (x0 + x1) / 2) - ((x1 - x0) / 2 - r), qy = std::fabs(py - (y0 + y1) / 2) - ((y1 - y0) / 2 - r);
            const float d = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;   // < 0 inside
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

// Value noise, for the marble.
float hash(int x, int y) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u; h = (h ^ (h >> 13)) * 1274126177u; return (float)(h & 0xFFFF) / 65535.0f; }
float noise(float x, float y) {
    const int ix = (int)std::floor(x), iy = (int)std::floor(y);
    const float fx = x - (float)ix, fy = y - (float)iy, u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
    const float a = hash(ix, iy), b = hash(ix + 1, iy), c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
float fbm(float x, float y) { float s = 0, k = 0.5f; for (int i = 0; i < 5; ++i) { s += k * noise(x, y); x *= 2.03f; y *= 2.03f; k *= 0.5f; } return s; }

// The Options screen's marble: pale grey, with soft darker veins.
void marble(Canvas& cv, float x0, float y0, float x1, float y1, float s) {
    for (int y = (int)y0; y < (int)y1; ++y)
        for (int x = (int)x0; x < (int)x1; ++x) {
            const float u = ((float)x - x0) / (90 * s), v = ((float)y - y0) / (90 * s);
            const float vein = std::pow(std::fabs(std::sin((u * 1.3f + v * 0.6f + 3.5f * fbm(u, v)) * 3.1416f)), 0.35f);
            const float l = 0.79f + 0.035f * vein - 0.03f * fbm(u * 3, v * 3) - 0.04f * ((float)y - y0) / (y1 - y0);
            const float c[3] = {l, l + 0.005f, l + 0.015f};
            cv.over(x, y, c, 1.0f);
        }
}

// A line in the given colour with a soft shadow, its middle at cx (spaced out, as the game's letters).
void words(Canvas& cv, const std::vector<uint32_t>& t, float size, float cx, float my, const float rgb[3], const float shade[3], float shade_a, float spread) {
    const float o = std::max(1.0f, size / 22);
    text(cv, t, size, cx + o, my + o, shade, shade_a, spread);
    text(cv, t, size, cx, my, rgb, 1.0f, spread);
    text(cv, t, size, cx + 0.45f * o, my, rgb, 0.6f, spread);   // (a touch bolder)
}

// Upper case, where the game writes its labels so (Latin letters only; ß and the rest are left as they are).
std::vector<uint32_t> upper(std::vector<uint32_t> t) {
    for (uint32_t& c : t)
        if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) c -= 32;
    return t;
}

// A button as the game's prompts show it: a dark disc with a pale ring, and on it the letter (Xbox, the Classic
// Controller) or the shape (PlayStation) in white.
void button(Canvas& cv, float cx, float cy, float r, char which) {
    for (int y = (int)(cy - r - 2); y <= (int)(cy + r + 2); ++y)
        for (int x = (int)(cx - r - 2); x <= (int)(cx + r + 2); ++x) {
            const float d = std::hypot((float)x + 0.5f - cx, (float)y + 0.5f - cy);
            const float in = std::clamp(r - d + 0.5f, 0.0f, 1.0f), ring = std::clamp(r * 0.14f - std::fabs(d - r * 0.9f) + 0.5f, 0.0f, 1.0f);
            const float c[3] = {0.30f, 0.30f, 0.32f};
            cv.over(x, y, c, 0.95f * in);
            cv.over(x, y, kBevel, 0.9f * ring);
        }
    const float line = std::max(1.5f, r * 0.17f);
    if (which == 'x' || which == 'o') {
        const float sz = r * (which == 'x' ? 0.4f : 0.42f);
        for (int y = (int)(cy - r); y <= (int)(cy + r); ++y)
            for (int x = (int)(cx - r); x <= (int)(cx + r); ++x) {
                const float px = (float)x + 0.5f - cx, py = (float)y + 0.5f - cy;
                float a;
                if (which == 'o') a = std::clamp(line / 2 - std::fabs(std::hypot(px, py) - sz) + 0.5f, 0.0f, 1.0f);
                else {
                    const float d = std::min(std::fabs(px - py), std::fabs(px + py)) * 0.7071f;
                    a = std::clamp(line / 2 - d + 0.5f, 0.0f, 1.0f) * std::clamp(sz + line / 2 - std::max(std::fabs(px), std::fabs(py)) + 0.5f, 0.0f, 1.0f);
                }
                cv.over(x, y, kWhite, a);
            }
        return;
    }
    const char t[2] = {which, 0};
    text(cv, codepoints(t), r * 1.35f, cx, cy, kWhite, 1.0f);
}

}  // namespace

// icons: TLS_ICONS (a, b: Xbox, A or B confirms; p, q: PlayStation, the cross or the circle confirms; none: the
// Classic Controller's own a and b).
void exitmenu_paint(int choice, int ww, int wh, MenuPicture& out, int language, const char* icons) {
    if (!fonts().ok || ww <= 0 || wh <= 0) return;
    const Words& w = kWords[language >= 0 && language < 6 ? language : 1];
    const float H = (float)std::min(wh, ww * 9 / 16), s = H / 720;   // (a tall window: as for its width)
    const float pw = 620 * s, head = 86 * s, band = 44 * s, row = 52 * s, body = 2 * row + 30 * s, foot = 18 * s;
    const float m = 14 * s, prompts = 62 * s;
    const float ph = head + band + body + foot;
    const int cw = (int)std::ceil(pw + 2 * m), ch = (int)std::ceil(ph + prompts + 2 * m);
    Canvas cv(cw, ch);
    const float x0 = m, y0 = m, x1 = m + pw, y1 = m + ph;
    const float e = std::max(2.0f, 6 * s);                             // the metal frame's width
    box(cv, x0 + 6 * s, y0 + 8 * s, x1 + 6 * s, y1 + 8 * s, 4 * s, kBlack, kBlack, 0.35f);   // its shadow
    box(cv, x0, y0, x1, y1, 3 * s, kMetalTop, kMetalLow, 1.0f);
    box(cv, x0 + 1, y0, x1 - 1, y0 + std::max(1.0f, s), 0, kBevel, kBevel, 0.8f);           // the frame's lit top edge
    // the head: dark, the title on it with a blue line under it that runs out to the right
    box(cv, x0 + e, y0 + e, x1 - e, y0 + head, 0, kHeadTop, kHeadLow, 1.0f);
    g_title_face = true;
    const auto title = codepoints(w.title);
    const float tsize = 50 * s, tx = x0 + e + 34 * s, tw = measure(title, tsize, 1.5f * s);
    g_title_face = false;
    {
        std::vector<std::array<float, 3>> swoosh;                    // a faint blue sweep behind the title, as the game's
        for (int i = 0; i <= 40; ++i) {
            const float t = (float)i / 40;
            swoosh.push_back({tx - 14 * s + t * (tw + 150 * s), y0 + head * (0.78f - 0.5f * std::sin(t * 3.1416f) * (1 - t * 0.6f)), (0.6f + 2.4f * std::sin(t * 3.1416f)) * s});
        }
        stroke(cv, swoosh, kLine, 0.35f);
    }
    const float ly = y0 + head * 0.74f;
    for (int x = (int)(tx + tw * 0.15f); x < (int)(x1 - e - 14 * s); ++x) {
        const float fade = std::clamp(((float)x - tx) / (40 * s), 0.0f, 1.0f);
        for (int k = 0; k < (int)std::ceil(3 * s); ++k) cv.over(x, (int)ly + k, kLine, 0.95f * fade);
        cv.over(x, (int)ly - 1, kLine, 0.3f * fade);
    }
    g_title_face = true;
    {
        const float o = std::max(1.0f, 2 * s);
        const float glow[3] = {0.30f, 0.40f, 0.85f};
        for (float dx : {-o, 0.0f, o}) for (float dy : {-o, 0.0f, o}) text(cv, title, tsize, tx + tw / 2 + dx, y0 + head * 0.47f + dy, glow, 0.45f, 1.5f * s);
        const float blue[3] = {0.35f, 0.45f, 0.80f};
        text(cv, title, tsize, tx + tw / 2, y0 + head * 0.47f + o, blue, 0.7f, 1.5f * s);
        text(cv, title, tsize, tx + tw / 2, y0 + head * 0.47f, kWhite, 1.0f, 1.5f * s);
    }
    g_title_face = false;
    // the blue band with the question
    const float by0 = y0 + head + 4 * s, by1 = by0 + band;
    marble(cv, x0 + e, y0 + head, x1 - e, y1 - foot, s);
    box(cv, x0 + e + 4 * s, by0, x1 - e - 4 * s, by1, 0, kBandTop, kBandLow, 1.0f);
    box(cv, x0 + e + 4 * s, by0, x1 - e - 4 * s, by0 + std::max(1.0f, s), 0, kBevel, kBevel, 0.5f);
    const auto ask = upper(codepoints(w.ask));
    const float asize = 26 * s;
    words(cv, ask, asize, x0 + e + 18 * s + measure(ask, asize, 2 * s) / 2, (by0 + by1) / 2, kWhite, kBlack, 0.45f, 2 * s);
    // the choices on the marble, the lit one on a dark blue bar
    const float csize = 30 * s;                                     // (in the title's letters: the Options' values are so)
    g_title_face = true;
    for (int i = 0; i < 2; ++i) {
        const auto t = codepoints(i ? w.leave : w.stay);
        const float cy = by1 + 16 * s + row * ((float)i + 0.5f), cx = (x0 + x1) / 2;
        const float bx0 = x0 + 80 * s, bx1 = x1 - 80 * s;
        if (i == choice) {
            box(cv, bx0, cy - row * 0.36f, bx1, cy + row * 0.36f, 0, kBarTop, kBarLow, 0.92f);
            frame(cv, bx0, cy - row * 0.36f, bx1, cy + row * 0.36f, std::max(1.0f, 1.5f * s), kBarEdge, 0.95f);
            words(cv, t, csize, cx, cy, kWhite, kBlack, 0.5f, 1.0f * s);
        } else words(cv, t, csize, cx, cy, kInk, kWhite, 0.55f, 1.0f * s);
        out.at[i][0] = (int)bx0; out.at[i][1] = (int)(cy - row / 2); out.at[i][2] = (int)(bx1 - bx0); out.at[i][3] = (int)row;
    }
    g_title_face = false;
    // the foot: the frame's dark lower bar
    box(cv, x0 + e, y1 - foot, x1 - e, y1 - e * 0.5f, 0, kHeadLow, kHeadTop, 1.0f);
    // the prompts under the panel: BACK at the left, SELECT at the right, each its word over its button
    char take = 'a', back = 'b';
    if (icons && *icons == 'a') take = 'A', back = 'B';
    if (icons && *icons == 'b') take = 'B', back = 'A';
    if (icons && *icons == 'p') take = 'x', back = 'o';
    if (icons && *icons == 'q') take = 'o', back = 'x';
    const float psize = 19 * s, r = 13 * s, py = y1 + 22 * s;
    const auto t_back = upper(codepoints(w.back)), t_take = upper(codepoints(w.take));
    const float pxl = x0 + 60 * s, pxr = x1 - 60 * s;
    words(cv, t_back, psize, pxl, py, kWhite, kBlack, 0.6f, 1.5f * s);
    button(cv, pxl, py + 27 * s, r, back);
    words(cv, t_take, psize, pxr, py, kWhite, kBlack, 0.6f, 1.5f * s);
    button(cv, pxr, py + 27 * s, r, take);
    out.w = cw; out.h = ch;
    out.rgba.resize((size_t)cw * ch * 4);
    for (size_t i = 0; i < out.rgba.size(); ++i) out.rgba[i] = (uint8_t)std::lround(255 * std::clamp(cv.px[i], 0.0f, 1.0f));
}

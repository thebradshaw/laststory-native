// The Last Story — the short messages of the save states, drawn for the window (wiikit's state.h asks for the
// picture): light letters on a dark strip with round ends, in the font SETUP uses.
#include "state.h"
#include <algorithm>
#include <cmath>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "../setup/stb_truetype.h"

// Jura SemiBold (SIL Open Font License, setup/fonts), put into the program as it is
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
        ".globl " SYM(notice_font) "\n"
        ".balign 16\n" SYM(notice_font) ": .incbin \"" NOTICE_FONT "\"\n"
        ".text\n");
extern "C" const unsigned char notice_font[];

void notice_paint(const std::string& text, int window_h, int& w, int& h, std::vector<uint8_t>& rgba) {
    static stbtt_fontinfo font;
    static const bool ready = stbtt_InitFont(&font, notice_font, 0) != 0;
    if (!ready) { w = h = 0; return; }
    const float size = std::max(14.0f, (float)window_h / 34), k = stbtt_ScaleForMappingEmToPixels(&font, size);
    int up, down, gap;
    stbtt_GetFontVMetrics(&font, &up, &down, &gap);
    float wide = 0;
    auto step = [&](size_t i) {
        int adv, left;
        stbtt_GetCodepointHMetrics(&font, (uint8_t)text[i], &adv, &left);
        return k * (float)(adv + (i + 1 < text.size() ? stbtt_GetCodepointKernAdvance(&font, (uint8_t)text[i], (uint8_t)text[i + 1]) : 0));
    };
    for (size_t i = 0; i < text.size(); ++i) wide += step(i);
    h = (int)std::lround(size * 1.9f);
    w = (int)std::ceil(wide) + h;
    std::vector<float> ink((size_t)w * h, 0);
    float x = (float)h / 2;
    const float base = (float)h / 2 + k * (float)(up + down) / 2;
    for (size_t i = 0; i < text.size(); ++i) {
        int gw, gh, ox, oy;
        const float fx = x - std::floor(x);
        if (unsigned char* g = stbtt_GetCodepointBitmapSubpixel(&font, k, k, fx, 0, (uint8_t)text[i], &gw, &gh, &ox, &oy)) {
            for (int r = 0; r < gh; ++r)
                for (int c = 0; c < gw; ++c) {
                    const int px = (int)std::floor(x) + ox + c, py = (int)std::lround(base) + oy + r;
                    if (px >= 0 && py >= 0 && px < w && py < h) { float& v = ink[(size_t)py * w + px]; v = std::max(v, (float)g[r * gw + c] / 255); }
                }
            stbtt_FreeBitmap(g, nullptr);
        }
        x += step(i);
    }
    rgba.resize((size_t)w * h * 4);                  // (colours times their alpha)
    const float R = (float)h / 2;
    for (int r = 0; r < h; ++r)
        for (int c = 0; c < w; ++c) {
            const float cx = std::clamp((float)c + 0.5f, R, (float)w - R), d = std::hypot((float)c + 0.5f - cx, (float)r + 0.5f - R);
            const float strip = 0.72f * std::clamp(R - d, 0.0f, 1.0f), i = ink[(size_t)r * w + c] * std::clamp(R - d, 0.0f, 1.0f);
            const float a = i + strip * (1 - i);
            uint8_t* o = &rgba[((size_t)r * w + c) * 4];
            const float light[3] = {0.96f, 0.94f, 0.90f}, dark[3] = {0.07f, 0.07f, 0.09f};
            for (int j = 0; j < 3; ++j) o[j] = (uint8_t)std::lround(255 * (light[j] * i + dark[j] * strip * (1 - i)));
            o[3] = (uint8_t)std::lround(255 * a);
        }
}

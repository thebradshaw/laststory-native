// SETUP: the launcher. It walks the player from their own disc image to the game's title screen, in the
// look of that screen: pale and empty, thin black letters, a small grey PUSH with rings, dust in the air.
// The game opens behind it; when its title screen is up (as pale and empty), this one dissolves into it.
// All that is drawn here is drawn by this program: it holds no pictures of the game's.
#include "soundtrack.h"
#include "work.h"
#include "retro.h"
#include "../tools/achievement_list.h"
#include "rc_api_request.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <random>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

extern "C" {
extern const unsigned char setup_serif[], setup_sans[], setup_music[], setup_music_end[];
struct stb_vorbis;
stb_vorbis* stb_vorbis_open_memory(const unsigned char* data, int len, int* error, const void* alloc);
int stb_vorbis_get_samples_float_interleaved(stb_vorbis* f, int channels, float* buffer, int num_floats);
int stb_vorbis_seek_start(stb_vorbis* f);
}

const char* const kVersion = "1.3 test 8";                 // (tools/tls.cpp has it too)

namespace {
constexpr float kPi = 3.14159265f;
struct Color { Uint8 r, g, b; };
constexpr Color kInk{16, 13, 6}, kGrey{112, 112, 114}, kFaint{160, 160, 162}, kWhite{255, 255, 255};

SDL_Window* window;
SDL_Renderer* ren;
float W, H, S = 1, OX, OY;                           // the window's pixels; the 1280x720 page on it: scale, corner
float page = 1;                                      // how much of the page shows, 0 to 1
double now;                                          // seconds

// ---- textures made here ------------------------------------------------------------------------
SDL_Texture* make(int w, int h, const std::function<std::array<float, 4>(float, float)>& at) {    // 0 to 255 each
    std::vector<Uint8> px((size_t)w * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto c = at(x + 0.5f, y + 0.5f);
            for (int i = 0; i < 4; ++i) px[((size_t)y * w + x) * 4 + i] = (Uint8)std::clamp(c[i] + 0.5f, 0.0f, 255.0f);
        }
    SDL_Texture* t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
    SDL_UpdateTexture(t, nullptr, px.data(), w * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}
SDL_Texture *paper, *dot, *note_on, *note_off, *grain[4];
int paper_w, paper_h;
void make_paper() {
    if (paper && paper_w == (int)W && paper_h == (int)H) return;
    if (paper) SDL_DestroyTexture(paper);
    paper_w = (int)W; paper_h = (int)H;
    std::minstd_rand rnd(1);
    std::uniform_real_distribution<float> u(-0.5f, 0.5f);
    paper = make(paper_w, paper_h, [&](float x, float y) {                     // the title screen's shading
        const float a = std::fabs(x / W * 2 - 1), b = std::fabs(y / H * 2 - 1);
        const float v = 220 - 24 * (std::pow(a, 6.0f) + std::pow(b, 6.0f)) - 52 * std::pow(a * b, 2.6f) + u(rnd);
        return std::array<float, 4>{v, v, v, 255};
    });
    SDL_SetTextureBlendMode(paper, SDL_BLENDMODE_NONE);
}
void make_shapes() {
    dot = make(256, 256, [](float x, float y) {
        return std::array<float, 4>{255, 255, 255, 255 * std::clamp(126 - std::hypot(x - 128, y - 128), 0.0f, 1.0f)};
    });
    auto notes = [](bool off) {                      // two notes under one beam; struck through when off
        return make(96, 96, [off](float x, float y) {
            auto box = [&](float x0, float y0, float x1, float y1) { return std::max({x0 - x, x - x1, y0 - y, y - y1}); };
            auto head = [&](float cx, float cy) {
                const float a = x - cx, b = y - cy, u = a * 0.94f - b * 0.34f, v = a * 0.34f + b * 0.94f;
                return (std::hypot(u / 11, v / 8) - 1) * 8;
            };
            const float slant = 18 - (x - 36) * 0.18f;                          // the beam's upper edge
            const float beam = std::max({slant - y, y - slant - 11, 34 - x, x - 74});
            float d = std::min({head(27, 70), head(65, 63), beam, box(33, 24, 38, 69), box(69, 17, 74, 62)});
            if (off) {
                const float line = std::fabs(x - y) * 0.7071f, end = std::fabs(x + y - 96) * 0.7071f - 46;
                d = std::min(std::max(d, 8 - line), std::max(line - 3, end));
            }
            return std::array<float, 4>{255, 255, 255, 255 * std::clamp(0.5f - d / 1.6f, 0.0f, 1.0f)};
        });
    };
    note_on = notes(false);
    note_off = notes(true);
    for (int k = 0; k < 4; ++k)                      // a grain of dust: lighter inside, a soft brown rim
        grain[k] = make(48, 48, [k](float x, float y) {
            const float dx = (x - 24) / (k == 3 ? 7 : 15), dy = (y - 24) / (k == 1 ? 11 : 17), t = std::atan2(dy, dx);
            const float r = std::hypot(dx, dy) * (1 + 0.16f * std::sin(2 * t + k) + 0.1f * std::sin(3 * t + 2 * k));
            const float in = std::clamp((0.8f - r) * 4, 0.0f, 1.0f), rim = std::exp(-std::pow((r - 0.85f) / 0.16f, 2.0f));
            return std::array<float, 4>{150 + 95 * in, 140 + 103 * in, 112 + 126 * in, 255 * std::max(0.5f * in, 0.42f * rim)};
        });
}

// ---- text --------------------------------------------------------------------------------------
enum Font { Serif, Sans };
stbtt_fontinfo fonts[2];
struct Text { SDL_Texture* t; float w, base; int tw, th; double used; };
std::map<std::string, Text> texts;
const Text& text(Font f, float size, const std::string& s, float spacing = 0) {
    const float px = std::max(4.0f, std::round(size * S * 4) / 4);
    const std::string key = std::to_string(f) + "|" + std::to_string(px) + "|" + std::to_string(spacing) + "|" + s;
    if (auto i = texts.find(key); i != texts.end()) { i->second.used = now; return i->second; }
    if (texts.size() > 300)
        std::erase_if(texts, [](const auto& i) {
            if (now - i.second.used <= 2) return false;
            SDL_DestroyTexture(i.second.t);
            return true;
        });
    const float k = stbtt_ScaleForMappingEmToPixels(&fonts[f], px);
    std::vector<Uint32> codes;
    for (const char* p = s.c_str(); Uint32 c = SDL_StepUTF8(&p, nullptr);) codes.push_back(c);
    int up, down, gap;
    stbtt_GetFontVMetrics(&fonts[f], &up, &down, &gap);
    float w = 0;
    std::vector<float> at;
    for (size_t i = 0; i < codes.size(); ++i) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&fonts[f], (int)codes[i], &adv, &lsb);
        at.push_back(w);
        w += (float)adv * k + spacing * S;
        if (i + 1 < codes.size()) w += k * (float)stbtt_GetCodepointKernAdvance(&fonts[f], (int)codes[i], (int)codes[i + 1]);
    }
    if (!codes.empty()) w -= spacing * S;
    const int tw = std::max(1, (int)std::ceil(w) + 8), th = (int)std::ceil((float)(up - down) * k) + 8, base = (int)std::ceil((float)up * k) + 4;
    std::vector<Uint8> a((size_t)tw * th);
    for (size_t i = 0; i < codes.size(); ++i) {
        const float x = at[i] + 4, fx = x - std::floor(x);
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBoxSubpixel(&fonts[f], (int)codes[i], k, k, fx, 0, &x0, &y0, &x1, &y1);
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw <= 0 || gh <= 0) continue;
        std::vector<Uint8> g((size_t)gw * gh);
        stbtt_MakeCodepointBitmapSubpixel(&fonts[f], g.data(), gw, gh, gw, k, k, fx, 0, (int)codes[i]);
        for (int y = 0; y < gh; ++y)
            for (int c = 0; c < gw; ++c) {
                const int px2 = (int)std::floor(x) + x0 + c, py = base + y0 + y;
                if (px2 >= 0 && px2 < tw && py >= 0 && py < th) { Uint8& to = a[(size_t)py * tw + px2]; to = std::max(to, g[(size_t)y * gw + c]); }
            }
    }
    Text t{make(tw, th, [&](float x, float y) { return std::array<float, 4>{255, 255, 255, (float)a[(size_t)y * tw + (size_t)x]}; }), w / S, (float)base, tw, th, now};
    return texts[key] = t;
}
enum Align { Left, Mid, Right };
float write(Font f, float size, const std::string& s, float x, float y, Color c, Align al = Mid, float alpha = 1, float spacing = 0) {    // y: the line it stands on
    if (s.empty()) return 0;
    const Text& t = text(f, size, s, spacing);
    if (al == Mid) x -= t.w / 2;
    if (al == Right) x -= t.w;
    SDL_SetTextureColorMod(t.t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(t.t, (Uint8)(255 * std::clamp(alpha * page, 0.0f, 1.0f)));
    const SDL_FRect to{std::round(OX + x * S) - 4, std::round(OY + y * S) - t.base, (float)t.tw, (float)t.th};
    SDL_RenderTexture(ren, t.t, nullptr, &to);
    return t.w;
}
// Over as many lines as it takes; returns how many.
int paragraph(float size, const std::string& s, float x, float y, float wide, float line, Color c, float alpha = 1) {
    std::string now_, word;
    int n = 0;
    auto put = [&] { write(Sans, size, now_, x, y + line * (float)n++, c, Mid, alpha); };
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i < s.size() && s[i] != ' ') { word += s[i]; continue; }
        const std::string more = now_.empty() ? word : now_ + " " + word;
        if (!now_.empty() && text(Sans, size, more).w > wide) { put(); now_ = word; } else now_ = more;
        word.clear();
    }
    if (!now_.empty()) put();
    return n;
}

// ---- shapes ------------------------------------------------------------------------------------
void ring(float x, float y, float r, float wide, Color c, float alpha, float part = 1);
void disc(float x, float y, float r, Color c, float alpha) {
    if (r < 8) return ring(x, y, r / 2, r, c, alpha);         // too small for the picture to stay round
    SDL_SetTextureColorMod(dot, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(dot, (Uint8)(255 * std::clamp(alpha * page, 0.0f, 1.0f)));
    const float k = r * S * 128 / 126;
    const SDL_FRect to{OX + x * S - k, OY + y * S - k, 2 * k, 2 * k};
    SDL_RenderTexture(ren, dot, nullptr, &to);
}
// A ring, or a part of one from the top round to the right, with soft edges.
void ring(float x, float y, float r, float wide, Color c, float alpha, float part) {
    if (alpha <= 0 || part <= 0) return;
    constexpr int N = 128;
    const float soft = 0.75f / S, rs[4] = {r - wide / 2 - soft, r - wide / 2 + soft, r + wide / 2 - soft, r + wide / 2 + soft};
    const float a = std::clamp(alpha * page, 0.0f, 1.0f);
    std::vector<SDL_Vertex> v;
    std::vector<int> id;
    const int n = std::max(1, (int)std::ceil(N * part));
    for (int i = 0; i <= n; ++i) {
        const float t = 2 * kPi * part * (float)i / (float)n - kPi / 2;
        for (int k = 0; k < 4; ++k) {
            v.push_back({{OX + (x + rs[k] * std::cos(t)) * S, OY + (y + rs[k] * std::sin(t)) * S},
                         {(float)c.r / 255, (float)c.g / 255, (float)c.b / 255, k == 0 || k == 3 ? 0 : a}, {0, 0}});
            if (i < n && k < 3) { const int b = i * 4 + k; for (int q : {b, b + 1, b + 4, b + 1, b + 5, b + 4}) id.push_back(q); }
        }
    }
    SDL_RenderGeometry(ren, nullptr, v.data(), (int)v.size(), id.data(), (int)id.size());
}
// A straight line wide units across, with soft sides.
void stroke(float x0, float y0, float x1, float y1, float wide, Color c, float alpha) {
    const float a = std::clamp(alpha * page, 0.0f, 1.0f), l = std::hypot(x1 - x0, y1 - y0);
    if (a <= 0 || l <= 0) return;
    const float nx = (y0 - y1) / l, ny = (x1 - x0) / l, soft = 0.75f / S, ws[4] = {-wide / 2 - soft, -wide / 2 + soft, wide / 2 - soft, wide / 2 + soft};
    SDL_Vertex v[8];
    for (int e = 0; e < 2; ++e)
        for (int k = 0; k < 4; ++k)
            v[e * 4 + k] = {{OX + ((e ? x1 : x0) + nx * ws[k]) * S, OY + ((e ? y1 : y0) + ny * ws[k]) * S},
                            {(float)c.r / 255, (float)c.g / 255, (float)c.b / 255, k == 0 || k == 3 ? 0 : a}, {0, 0}};
    const int id[] = {0, 1, 4, 1, 5, 4, 1, 2, 5, 2, 6, 5, 2, 3, 6, 3, 7, 6};
    SDL_RenderGeometry(ren, nullptr, v, 8, id, 18);
}
void rule(float x0, float x1, float y, Color c, float alpha) {                 // a line that fades out at its ends
    const float a = std::clamp(alpha * page, 0.0f, 1.0f), h = std::max(1.0f, std::round(S)) / 2, m = (x0 + x1) / 2;
    const float yy = std::round(OY + y * S) + h;
    SDL_Vertex v[6];
    int i = 0;
    for (float x : {x0, m, x1})
        for (float s : {-1.0f, 1.0f}) v[i++] = {{OX + x * S, yy + s * h}, {(float)c.r / 255, (float)c.g / 255, (float)c.b / 255, x == m ? a : 0}, {0, 0}};
    const int id[] = {0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4};
    SDL_RenderGeometry(ren, nullptr, v, 6, id, 12);
}

struct Mote { float x, y, r, vx, vy, turn, spin, a; int kind; };
std::vector<Mote> motes;
void make_motes() {
    std::mt19937 g{std::random_device{}()};
    std::uniform_real_distribution<float> u(0, 1);
    for (int i = 0; i < 34; ++i)
        motes.push_back({u(g), u(g), 2.5f + 7 * std::pow(u(g), 3.0f), (u(g) - 0.4f) * 0.012f, -0.004f - 0.012f * u(g), 360 * u(g), (u(g) - 0.5f) * 24, 0.35f + 0.5f * u(g), (int)(u(g) * 4) & 3});
}
void backdrop(float dt) {
    const SDL_FRect all{0, 0, W, H};
    SDL_RenderTexture(ren, paper, nullptr, &all);
    for (Mote& m : motes) {
        m.x += m.vx * dt; m.y += m.vy * dt; m.turn += m.spin * dt;
        if (m.y < -0.03f) { m.y = 1.03f; }
        if (m.x < -0.03f) m.x = 1.03f;
        if (m.x > 1.03f) m.x = -0.03f;
        const float r = m.r * S * 1.6f;
        const SDL_FRect to{m.x * W - r, m.y * H - r, 2 * r, 2 * r};
        SDL_SetTextureAlphaMod(grain[m.kind], (Uint8)(255 * m.a));
        SDL_RenderTextureRotated(ren, grain[m.kind], nullptr, &to, m.turn, nullptr, SDL_FLIP_NONE);
    }
}

// ---- what the player does ----------------------------------------------------------------------
enum Act { None, Up, Down, Less, More, Yes, No, Before, Next, Reset, Music };
enum Device { Keys, Pad } device = Keys;
struct Spot { SDL_FRect r; int item; Act act; };     // where the mouse can go on this page
std::vector<Spot> spots;
void spot(float x, float y, float w, float h, int item, Act act = Yes) { spots.push_back({{x, y, w, h}, item, act}); }

// The pictures of the buttons: those of an Xbox pad, or with ICONS=playstation those of a PlayStation pad.
Settings settings;
bool play_icons() { return settings.get("ICONS") == "playstation"; }
// A, B, X, Y as a PlayStation pad marks the same places: the cross, circle, square and triangle, white on (x, y).
void play_mark(char b, float x, float y, float r) {
    const float k = r * 0.42f, w = r * 0.16f;
    switch (b) {
    case 'A': stroke(x - k, y - k, x + k, y + k, w, kWhite, 1); stroke(x + k, y - k, x - k, y + k, w, kWhite, 1); break;
    case 'B': ring(x, y, k * 1.05f, w, kWhite, 1); break;
    case 'X':
        stroke(x - k, y - k, x + k + w / 2, y - k, w, kWhite, 1); stroke(x + k, y - k, x + k, y + k + w / 2, w, kWhite, 1);
        stroke(x + k, y + k, x - k - w / 2, y + k, w, kWhite, 1); stroke(x - k, y + k, x - k, y - k - w / 2, w, kWhite, 1);
        break;
    case 'Y': {
        const float t = y - k * 1.15f, b2 = y + k * 0.8f, h = k * 1.15f;
        stroke(x, t, x + h, b2, w, kWhite, 1); stroke(x + h, b2, x - h, b2, w, kWhite, 1); stroke(x - h, b2, x, t, w, kWhite, 1);
        break;
    }
    }
}
const char* play_name(const char* pad) {
    if (!SDL_strcmp(pad, "RB")) return "R1";
    if (!SDL_strcmp(pad, "LB")) return "L1";
    if (!SDL_strcmp(pad, "RT")) return "R2";
    if (!SDL_strcmp(pad, "LT")) return "L2";
    return pad;
}

void button(const char* pad, const char* key, const std::string& what, float& x, float y, Act act) {    // from the right to the left
    const float w = text(Sans, 15, what).w;
    const float x1 = x;
    write(Sans, 15, what, x, y, kGrey, Right);
    x -= w + 10;
    if (device == Pad && play_icons()) pad = play_name(pad);
    if (device == Pad && SDL_strlen(pad) == 1) {
        disc(x - 11, y - 5, 11, kGrey, 1);
        if (play_icons()) play_mark(*pad, x - 11, y - 5, 11);
        else write(Sans, 14, pad, x - 11, y, kWhite);
        x -= 22;
    } else {
        const char* s = device == Pad ? pad : key;
        const float kw = text(Sans, 13, s).w + 14;
        for (int side = 0; side < 2; ++side) disc(side ? x - 11 : x - kw + 11, y - 5, 11, kGrey, 1);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, kGrey.r, kGrey.g, kGrey.b, (Uint8)(255 * page));
        const float a = std::round(OX + (x - kw + 11) * S), b = std::round(OX + (x - 11) * S);
        const SDL_FRect mid{a, OY + (y - 16) * S, b - a, 22 * S};
        if (b > a) SDL_RenderFillRect(ren, &mid);
        write(Sans, 13, s, x - kw / 2, y - 0.5f, kWhite);
        x -= kw;
    }
    spot(x - 8, y - 24, x1 - x + 16, 38, -1, act);
    x -= 34;
}

enum Screen { Title, Menu, Disc, Working, Options, Undub, Pack, Fetch, Message, Leaving, Playing, Retro, Achieve };
Screen screen = Title, next = Title;
float turning = 0;                                   // above 0: the old page fades; below: the new one comes
int sel = 0, tab = 0, tab_next = 0;
float tab_turning = 0;                               // the same between the pages of the settings
bool quit = false;
std::unique_ptr<Job> job;
enum Work { Unpacking, Building, Voices, Textures } work;
std::string working, message_title, message;
Screen after = Menu;                                 // where a message leads
SDL_Process* game;
float note;                                          // how much of "getting ready" shows
double left_at;                                      // when the game was started
bool preparing = false;                              // the game waits for them
Effects effects;                                     // the graphics effects being built for this PC
int starts;                                          // of the game, for this Play
bool dissolving;                                     // into the game
double quiet_at;                                     // since when page and music are gone, before the game starts
bool uncover;                                        // the player would rather see the game now

int next_sel;
void turn(Screen s, int at = 0) { if (turning <= 0) { next = s; next_sel = at; turning = 1; } }
void turn_tab(int to) { if (to == tab_next) return; tab_next = to; if (tab_turning <= 0) tab_turning = std::max(0.01f, 1 + tab_turning); }    // from as far as the page had come
float ease(float t) { return t * t * (3 - 2 * t); }
void say(const std::string& title, const std::string& what, Screen then) { message_title = title; message = what; after = then; turn(Message); }

// ---- RetroAchievements (retro.h): signing in on its own page, the name and password typed in
RetroAccount account;
RetroAsk retro_ask;
enum RetroDoing { Nothing, SigningIn, LookingUp } retro_doing;
std::string retro_name, retro_password, retro_problem;
int retro_known = -1;                                // the disc: -1 not asked yet, 0 unknown to RetroAchievements, 1 known
std::string retro_hash;                              // the disc's, as asked about
std::atomic<bool> retro_hashing{false};
std::mutex retro_lock;
std::string retro_later;                             // what the hashing thread has to say
std::thread hash_thread;
bool typing() { return screen == Retro && turning <= 0 && !account.signed_in() && sel < 2 && retro_doing != SigningIn; }
void retro_look_up() {
    retro_hash = disc_hash();
    retro_known = -1;
    if (!retro_hash.empty() && retro_doing == Nothing) { retro_doing = LookingUp; retro_ask.look_up(retro_hash); }
}
int retro_menu_at();                                 // (its line in the menu)
// ---- the port's own achievements (tools/achievement_list.h): what the game has written to achievements.txt
AchievementsKept kept;
int ach_top = 0;                                     // the first of the list's lines shown
constexpr int kAchRows = 3, kAchShown = 6;           // the switches above the list; how many of its lines show
void open_achievements() { kept.load(); ach_top = 0; turn(Achieve); }
int unlocked_count() { int n = 0; for (const Achievement& a : kAchievements) n += kept.unlocked.count(a.id) ? 1 : 0; return n; }
void open_retro() {
    account.load();
    retro_problem.clear();
    retro_password.clear();
    if (retro_name.empty()) retro_name = account.user;
    turn(Retro);
    retro_look_up();
}
void retro_answered() {                              // a question to RetroAchievements has its answer
    if (retro_ask.thread.joinable()) retro_ask.thread.join();
    retro_ask.state = RetroAsk::Idle;
    const RetroDoing was = retro_doing;
    retro_doing = Nothing;
    if (was == SigningIn) {
        retro_password.clear();
        if (!retro_ask.ok) { retro_problem = retro_ask.problem; return; }
        account.user = retro_ask.user;
        account.token = retro_ask.token;
        if (!account.save()) retro_problem = "retroachievements.txt could not be written. Is this folder read-only?";
        sel = 0;
        if (retro_known < 0) retro_look_up();
    } else if (was == LookingUp) {
        retro_known = retro_ask.ok ? (retro_ask.game_id ? 1 : 0) : -1;
        if (!retro_ask.ok) retro_problem = retro_ask.problem;
    }
}
void on_retro_disc(void*, const char* const* files, int) {      // a disc chosen only to be named, not unpacked
    if (!files || !*files || retro_hashing) return;
    if (hash_thread.joinable()) hash_thread.join();
    retro_hashing = true;
    const std::string f = *files;
    hash_thread = std::thread([f] {
        std::string why;
        if (hash_disc(std::filesystem::path((const char8_t*)f.c_str()), why).empty()) { const std::lock_guard<std::mutex> l(retro_lock); retro_later = "That file could not be read: " + why; }
        retro_hashing = false;
    });
}

// Files come from a dialog (answered on any thread), or are dropped on the window.
std::mutex picked_lock;
std::string picked;
void on_pick(void*, const char* const* files, int) {
    if (!files || !*files) return;
    const std::lock_guard<std::mutex> l(picked_lock);
    picked = *files;
}
// The pack most players ask for. It is fetched by the browser, from where its makers offer it.
const char* const kPackPage = "https://forums.dolphin-emu.org/Thread-the-last-story-uhd-texture-pack";
std::unique_ptr<Watch> watch;
bool page_opened;
void open_page() {
    page_opened = true;
    if (!SDL_OpenURL(kPackPage)) SDL_Log("no browser: %s", SDL_GetError());
}
void fetch() {
    page_opened = false;
    watch = std::make_unique<Watch>();
    watch_downloads(*watch);
    turn(Fetch);
}
std::string found_pack(bool& before) {
    if (!watch) return {};
    const std::lock_guard<std::mutex> l(watch->lock);
    before = watch->before;
    return watch->found;
}

void pick() {
    static const SDL_DialogFileFilter packs[] = {{"Texture packs", "7z;zip;001;rar"}, {"All files", "*"}};
    if (screen == Fetch) { SDL_ShowOpenFileDialog(on_pick, nullptr, window, packs, 2, nullptr, false); return; }
    static const SDL_DialogFileFilter discs[] = {{"Wii disc images", "wbfs;iso;rvz;wia;ciso"}, {"All files", "*"}};
    if (screen == Disc) SDL_ShowOpenFileDialog(on_pick, nullptr, window, discs, 2, nullptr, false);
    else SDL_ShowOpenFolderDialog(on_pick, nullptr, window, nullptr, false);
}
void start_build() {
    job = std::make_unique<Job>();
    work = Building; working = "Building the game";
    build_program(*job);
    turn(Working);
}
bool ready() {                                       // to play. Looked at once a second: the pages ask at every frame
    static bool is = false;
    static double at = -9;
    if (now - at > 1) { at = now; is = game_ready() && program_ready(); }
    return is;
}
void take(const std::string& file) {
    const std::filesystem::path p((const char8_t*)file.c_str());
    if (screen == Disc) {
        if (const std::string why = disc_problem(p); !why.empty()) return say("Not this one", why, Disc);
        job = std::make_unique<Job>();
        work = Unpacking; working = "Unpacking your disc";
        unpack_disc(*job, p);
        turn(Working);
    } else if (screen == Undub) {
        job = std::make_unique<Job>();
        work = Voices; working = "Adding the Japanese voices";
        build_undub(*job, p);
        turn(Working);
    } else if (screen == Pack || screen == Fetch) {
        if (watch) watch->stop = true;
        job = std::make_unique<Job>();
        work = Textures; working = "Adding the texture pack";
        add_pack(*job, p);
        turn(Working);
    }
}

// ---- the music ---------------------------------------------------------------------------------
// It goes round for as long as SETUP shows, is gone before the game starts, whose own title
// music begins some seconds before its picture.
SDL_AudioStream* music;                              // null: this computer has nowhere to play it
float loud = 0;
bool music_on() { return settings.get("SETUP_MUSIC") != "0"; }
void SDLCALL more_music(void* v, SDL_AudioStream* to, int need, int) {
    auto* f = (stb_vorbis*)v;
    float b[2048];
    for (bool again = false; need > 0;) {
        const int n = stb_vorbis_get_samples_float_interleaved(f, 2, b, 2048) * 2 * (int)sizeof(float);
        if (n <= 0) { if (again) return; again = true; stb_vorbis_seek_start(f); continue; }
        again = false;
        SDL_PutAudioStreamData(to, b, n);
        need -= n;
    }
}
void start_music() {
    stb_vorbis* f = stb_vorbis_open_memory(setup_music, (int)(setup_music_end - setup_music), nullptr, nullptr);
    if (!f || !SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 44100};
    music = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, more_music, f);
    if (music) SDL_SetAudioStreamGain(music, 0);
    else SDL_Log("no music: %s", SDL_GetError());
}
void mix_music(float dt) {
    if (!music) return;
    const bool leaving = screen == Leaving || screen == Playing || (turning > 0 && next == Leaving), on = music_on() && !leaving && !soundtrack::sounding();
    const float was = loud;
    static bool risen = false;                       // it comes in very slowly as SETUP opens, quickly when switched on again
    risen = risen || loud >= 1 || (was > 0 && !on);
    loud = on ? std::min(1.0f, loud + dt / (risen ? 1.5f : 12.0f)) : std::max(0.0f, loud - dt / (leaving ? 2.8f : 0.4f));
    if (loud == was) return;
    if (was == 0) SDL_ResumeAudioStreamDevice(music);
    SDL_SetAudioStreamGain(music, 0.175f * loud * loud);
    if (loud == 0) SDL_PauseAudioStreamDevice(music);                            // it goes on from here next time
}
void music_button() {                                // in the corner of every page
    if (!music || screen == Leaving || screen == Playing) return;
    const bool on = music_on();
    float x = 1216;
    const float y = 54;
    if (on)
        for (int i = 0; i < 2; ++i) { const float t = (float)std::fmod(now / 3.43 + i * 0.5, 1.0); ring(x, y, 17 + 15 * t, 1.8f, kWhite, 0.95f * (1 - t) * std::min(1.0f, t * 6)); }
    disc(x, y, 18, kGrey, on ? 0.85f : 0.4f);
    SDL_Texture* t = on ? note_on : note_off;
    SDL_SetTextureAlphaMod(t, (Uint8)(255 * std::clamp(page, 0.0f, 1.0f)));
    const SDL_FRect to{OX + (x - 12.5f) * S, OY + (y - 12.5f) * S, 25 * S, 25 * S};
    SDL_RenderTexture(ren, t, nullptr, &to);
    x -= 24;
    button("Y", "M", "", x, y + 5, Music);
    spot(1160, 30, 80, 48, -1, Music);
}

const std::string& my_pack() {                       // looked for once a second: these pages ask at every frame
    static std::string is;
    static double at = -9;
    if (now - at > 1) { at = now; is = own_pack(); }
    return is;
}
std::string short_name(const std::string& folder) {  // its last part, not too long for a line
    const std::filesystem::path p((const char8_t*)folder.c_str());
    const auto n = (p.has_filename() ? p.filename() : p.parent_path().filename()).u8string();
    std::string s(n.begin(), n.end());
    if (s.size() > 44) { s.resize(41); while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back(); if (!s.empty() && (unsigned char)s.back() >= 0xC0) s.pop_back(); s += "..."; }
    return s;
}
// whether a setting's choice can be had: the voices need the patch, the textures their folder
bool offered(const Setting& s, const std::string& value) {
    if (!SDL_strcmp(s.name, "UNDUB")) return value == "0" || undub_ready();
    if (!SDL_strcmp(s.name, "HDTEX")) return value == "0" || (value == "own" ? !my_pack().empty() : hd_ready());
    return true;
}
struct Script { double at; std::string key; };       // (read_script)
std::vector<Script> script;
struct Item { std::string name, note; std::function<void()> act; };
std::vector<Item> menu() {
    std::vector<Item> m;
    if (ready()) m.push_back({"Play", "To the title screen", [] { left_at = 0; turn(Leaving); }});
    else if (game_ready()) m.push_back({"Build the game", "From your unpacked disc. A few minutes, once", start_build});
    else m.push_back({"Choose your disc", "The Last Story, USA or Europe", [] { turn(Disc); }});
    m.push_back({"Settings", "Picture, effects, controls, cheats, soundtrack", [] { settings.load(); turn(Options); }});
    if (game_ready()) {
        m.push_back({"Japanese voices", undub_ready() ? (settings.get("UNDUB") == "1" ? "Ready, switched on" : "Ready, switched off") : "Needs the undub patch",
                     [] { if (undub_ready()) { settings.values["UNDUB"] = settings.get("UNDUB") == "1" ? "0" : "1"; settings.save(); } else turn(Undub); }});
        const std::string own = my_pack();
        m.push_back({"Texture pack (Beta)", own.empty() ? std::string() : settings.get("HDTEX") == "own" ? "In use: " + short_name(own) : "", [] { turn(Pack); }});
        m.push_back({"Unpack a disc again", "Replaces the unpacked game, not your saves", [] { turn(Disc); }});
    }
    {
        static double kept_at = -10;                 // (the menu is drawn every frame: the file is read now and then)
        if (now - kept_at > 2) { kept.load(); kept_at = now; }
        const int n = unlocked_count();
        std::string note = settings.get("ACHIEVEMENTS") != "1" ? std::string("Switched off")
                         : n ? std::to_string(n) + " of " + std::to_string(kAchievementCount) + " unlocked"
                             : std::string("Unlocked as you play, kept on this PC");
        m.push_back({"Achievements", note, open_achievements});
    }
    m.push_back({"Quit", "", [] { quit = true; }});
    return m;
}
int retro_menu_at() { return (int)menu().size() - 2; }     // (the Achievements line)
std::vector<const Setting*> rows() {
    std::vector<const Setting*> r;
    for (const Setting& s : kSettings) if (s.page == tab) r.push_back(&s);
    return r;
}
// The Soundtrack page: the last of the settings' pages, with the disc's music in place of settings.
int soundtrack_tab() { return (int)kPages.size() - 1; }
float track_top = 0;                                 // the first line showing, as it scrolls
void play_or_pause() {
    const auto& t = soundtrack::tracks();
    if (sel < 0 || sel >= (int)t.size()) return;
    if (sel == soundtrack::playing()) soundtrack::pause(!soundtrack::paused());
    else soundtrack::play(sel);
}
std::string clock_text(float seconds) {
    const int s = std::max(0, (int)seconds);
    const std::string ss = std::to_string(s % 60);
    return std::to_string(s / 60) + ":" + (ss.size() < 2 ? "0" : "") + ss;
}
// What the screen SETUP is on is set to, and the most it can do at that size (0: it doesn't say)
struct Rate { float now = 0, most = 0; bool fast() const { return now >= 115; } };      // (115: as the game has it)
Rate screen_rate() {
    Rate r;
    if (const char* e = SDL_getenv("SETUP_SCREEN_HZ")) { SDL_sscanf(e, "%f,%f", &r.now, &r.most); return r; }      // testing: "60,120"
    const SDL_DisplayID d = SDL_GetDisplayForWindow(window);
    const SDL_DisplayMode* now = SDL_GetCurrentDisplayMode(d);
    if (!now) return r;
    r.now = r.most = now->refresh_rate;
    int n = 0;
    if (SDL_DisplayMode** all = SDL_GetFullscreenDisplayModes(d, &n)) {
        for (int i = 0; i < n; ++i) if (all[i]->w == now->w && all[i]->h == now->h) r.most = std::max(r.most, all[i]->refresh_rate);
        SDL_free(all);
    }
    return r;
}
std::string rate_help(const Rate& r) {
    if (r.now <= 0) return "";
    const std::string now = std::to_string((int)std::lround(r.now));
    if (!r.fast() && r.most >= 115)
        return " Your screen is set to " + now + " Hz but can do " + std::to_string((int)std::lround(r.most)) + ": choose that in the system's display settings for 120.";
    return " Your screen runs at " + now + " Hz.";
}
// Buttons on the pad for a setting (Setting::pad): "leftstick+rightshoulder", by SDL's names, in the order they
// went down. Recorded while they are held, until the first is let go.
struct Recording {
    std::string setting, hint;                       // empty: none under way
    std::vector<std::string> held;
    double until = 0;
} recording;
std::string pad_text(const std::string& v) {
    static const std::map<std::string, const char*> play = {
        {"a", "Cross"}, {"b", "Circle"}, {"x", "Square"}, {"y", "Triangle"}, {"back", "Create"}, {"start", "Options"}, {"guide", "PS"},
        {"leftstick", "L3"}, {"rightstick", "R3"}, {"leftshoulder", "L1"}, {"rightshoulder", "R1"}, {"lefttrigger", "L2"}, {"righttrigger", "R2"},
        {"misc1", "Mute"}};
    static const std::map<std::string, const char*> names = {
        {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"back", "View"}, {"start", "Menu"}, {"guide", "Xbox"}, {"leftstick", "LS"},
        {"rightstick", "RS"}, {"leftshoulder", "LB"}, {"rightshoulder", "RB"}, {"lefttrigger", "LT"}, {"righttrigger", "RT"}, {"dpup", "Up"},
        {"dpdown", "Down"}, {"dpleft", "Left"}, {"dpright", "Right"}, {"misc1", "Share"}, {"touchpad", "Touchpad"},
        {"paddle1", "P1"}, {"paddle2", "P2"}, {"paddle3", "P3"}, {"paddle4", "P4"}};
    std::string t;
    for (std::string all = v + "+", one; !all.empty(); all.erase(0, all.find('+') + 1)) {
        one = all.substr(0, all.find('+'));
        const char* name = nullptr;
        if (const auto i = names.find(one); i != names.end()) name = i->second;
        if (const auto i = play.find(one); play_icons() && i != play.end()) name = i->second;
        t += (t.empty() ? "" : " + ") + (name ? std::string(name) : one);
    }
    return t;
}
void record(const Setting& s) {
    recording = {s.name, "Hold the buttons together, then let go.", {}, now + 10};
    int n = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&n);
    SDL_free(pads);
    if (!n && script.empty()) { recording.hint = "No controller is connected."; recording.until = now + 3; }
}
void recorded(const std::string& button, bool down) {
    auto& held = recording.held;
    const bool has = std::find(held.begin(), held.end(), button) != held.end();
    if (down) { if (!has && held.size() < 3) held.push_back(button); return; }
    if (!has) return;                                // (what was pressed to get here)
    std::string v;
    for (const std::string& b : held) v += (v.empty() ? "" : "+") + b;
    // a button the game uses can't be given away alone
    const bool free = button == "leftstick" || button == "rightstick" || button.starts_with("paddle") || button == "misc1" || button == "touchpad";
    const bool save = recording.setting == "SAVE_PAD";
    held.clear();
    if (v.find('+') == std::string::npos && !free) { recording.hint = play_icons() ? "Hold at least two buttons, for example L3 and R1. (L3: press the left stick in.)" : "Hold at least two buttons, for example LS and RB. (LS: press the left stick in.)"; recording.until = now + 10; return; }
    if (!SDL_strcasecmp(settings.get(save ? "LOAD_PAD" : "SAVE_PAD").c_str(), v.c_str())) { recording.hint = "Those already " + std::string(save ? "load" : "save") + " a state. Hold others."; recording.until = now + 10; return; }
    settings.values[recording.setting] = v;
    recording = {};
}
void change(int by) {
    const Setting& s = *rows()[(size_t)sel];
    if (s.pad) {
        if (by < 0) settings.values[s.name] = s.choices[0].value; else record(s);
        return;
    }
    const std::string v = settings.get(s.name);
    const int n = (int)s.choices.size();
    int i = -1;
    for (int k = 0; k < n; ++k) if (!SDL_strcasecmp(s.choices[(size_t)k].value, v.c_str())) i = k;
    for (int k = 0; k < n; ++k) {                    // the next that can be had
        i = i < 0 ? 0 : (i + by + n) % n;
        if (offered(s, s.choices[(size_t)i].value)) break;
    }
    if (!offered(s, s.choices[(size_t)i].value)) return;
    settings.values[s.name] = s.choices[(size_t)i].value;
}

void act(Act a) {
    if (a == None || turning > 0) return;
    if (a == Music) {
        if (music && screen != Leaving && screen != Playing) { settings.values["SETUP_MUSIC"] = music_on() ? "0" : "1"; settings.save(); }
        return;
    }
    const bool back = a == No;
    auto step = [&](int n) { if (a == Up) sel = (sel + n - 1) % n; if (a == Down) sel = (sel + 1) % n; };
    switch (screen) {
    case Title:
        if (a == Yes) { if (game_ready()) turn(Menu); else turn(Disc); }
        if (back) quit = true;
        break;
    case Menu: {
        const auto m = menu();
        step((int)m.size());
        if (a == Yes) m[(size_t)sel].act();
        if (back) turn(Title);
        break;
    }
    case Disc: case Undub:
        if (a == Yes) pick();
        if (back) turn(Menu, screen == Undub ? 2 : 0);
        break;
    case Pack:
        step(2);
        if (a == Yes) { if (sel == 0) fetch(); else pick(); }
        if (back) turn(Menu, 3);
        break;
    case Fetch: {
        bool before = false;
        const std::string f = found_pack(before);
        if (a == Yes) { if (!f.empty() && before) take(f); else pick(); }
        if (a == Reset) open_page();
        if (back) { watch->stop = true; turn(Pack); }
        break;
    }
    case Working:
        if (back && job) job->stop = true;
        break;
    case Options:
        if (tab_turning > 0 && a != Before && a != Next && !back) break;
        if (tab == soundtrack_tab() && a != Before && a != Next && !back) {
            step(std::max(1, (int)soundtrack::tracks().size()));
            if (a == Yes) play_or_pause();
            if (a == Less || a == More) soundtrack::seek(a == More ? 10.0f : -10.0f);
            if (a == Reset) soundtrack::stop();
            break;
        }
        step((int)rows().size());
        if (a == Less) change(-1);
        if (a == More || a == Yes) change(1);
        if (a == Before || a == Next) turn_tab((tab_next + (a == Next ? 1 : (int)kPages.size() - 1)) % (int)kPages.size());
        if (a == Reset) settings.reset(tab);
        if (back) {
            soundtrack::stop();
            if (!settings.save()) say("Not saved", "settings.txt could not be written. Is this folder read-only?", Menu);
            else turn(Menu, 1);
        }
        break;
    case Message:
        if (a == Yes || back) turn(after);
        break;
    case Retro:
        if (retro_doing == SigningIn) break;
        if (!account.signed_in()) {
            step(3);
            if (a == Yes) {
                if (sel < 2) sel++;
                if (sel == 2 && a == Yes && !retro_name.empty() && !retro_password.empty()) {
                    retro_problem.clear();
                    retro_doing = SigningIn;
                    retro_ask.sign_in(retro_name, retro_password);
                } else if (sel == 2 && (retro_name.empty() || retro_password.empty())) sel = retro_name.empty() ? 0 : 1;
            }
        } else {
            step(3);
            auto flip = [](const char* k) { settings.values[k] = settings.get(k) == "1" ? "0" : "1"; settings.save(); };
            if ((a == Yes || a == Less || a == More) && sel == 0) flip("RA");
            if ((a == Yes || a == Less || a == More) && sel == 1) flip("RA_MESSAGES");
            if (a == Yes && sel == 2) { account = {}; account.save(); retro_name.clear(); sel = 0; }
            if (a == Reset && !retro_hashing) {
                static const SDL_DialogFileFilter discs[] = {{"Wii disc images", "wbfs;iso;rvz;wia;ciso"}, {"All files", "*"}};
                SDL_ShowOpenFileDialog(on_retro_disc, nullptr, window, discs, 2, nullptr, false);
            }
        }
        if (back) turn(Achieve, 2);
        break;
    case Achieve: {
        step(kAchRows + kAchievementCount);
        auto flip = [](const char* k) { settings.values[k] = settings.get(k) == "1" ? "0" : "1"; settings.save(); };
        if ((a == Yes || a == Less || a == More) && sel == 0) flip("ACHIEVEMENTS");
        if ((a == Yes || a == Less || a == More) && sel == 1) flip("ACH_MESSAGES");
        if (a == Yes && sel == 2) open_retro();
        const int at = sel - kAchRows;               // (the list scrolls with the chosen line)
        if (at < 0) ach_top = 0;
        else if (at < ach_top) ach_top = at;
        else if (at >= ach_top + kAchShown) ach_top = at - kAchShown + 1;
        if (back) turn(Menu, retro_menu_at());
        break;
    }
    case Leaving: uncover = game && now - left_at > 3; break;
    default: break;
    }
}

// ---- the pages ---------------------------------------------------------------------------------
void push(float x, float y, const char* word) {      // the title screen's PUSH, with its rings going out
    write(Sans, 13, word, x, y - 25, kGrey, Mid, 1, 2.5f);
    for (int i = 0; i < 2; ++i) {
        const float t = (float)std::fmod(now / 2.4 + i * 0.5, 1.0);
        ring(x, y, 13 + 22 * t, 2.2f, kWhite, 0.95f * (1 - t) * std::min(1.0f, t * 6));
    }
    disc(x, y, 14, kGrey, 0.85f);
    ring(x, y, 10.5f, 1, kWhite, 0.7f);
    if (device == Pad) write(Sans, 14, "A", x, y + 5, kWhite);
    else disc(x, y, 4, kWhite, 0.9f);
}
void heading(const std::string& s) {
    write(Serif, 46, s, 640, 122, kInk, Mid, 1, 1.5f);
    rule(340, 940, 146, kGrey, 0.6f);
}
void marker(float x, float y) {                      // the chosen line's small ring
    const float t = (float)std::fmod(now / 1.8, 1.0);
    ring(x, y, 5 + 8 * t, 1.6f, kWhite, 0.95f * (1 - t));
    disc(x, y, 4.5f, kGrey, 1);
}
void bars(float x, float y, bool moving) {           // the piece playing: three small bars, going up and down
    for (int i = 0; i < 3; ++i) {
        const float h = moving ? 5 + 7 * (0.5f + 0.5f * (float)std::sin(now * (5.1 + 1.7 * i) + i * 2.1)) : 4;
        stroke(x + 7.0f * (float)i, y, x + 7.0f * (float)i, y - h, 3, kInk, 0.8f);
    }
}
void draw_soundtrack() {
    const auto& t = soundtrack::tracks();
    const float hy = 676;
    float hx = 1216;
    if (t.empty()) {
        paragraph(20, game_ready() ? "No music was found in the unpacked game." : "The music comes from your own disc. Choose it in the menu first.", 640, 330, 720, 31, kInk);
    } else {
        constexpr int kRows = 7;
        constexpr float y0 = 206, step = 50;
        const float top = std::clamp((float)sel - 3, 0.0f, std::max(0.0f, (float)t.size() - kRows));
        track_top += (top - track_top) * std::min(1.0f, 0.2f);
        if (std::fabs(top - track_top) < 0.002f) track_top = top;
        const int first = std::max(0, (int)std::floor(track_top) - 1), last = std::min((int)t.size() - 1, (int)std::ceil(track_top) + kRows);
        for (int i = first; i <= last; ++i) {
            const float k = (float)i - track_top, y = y0 + step * k;
            const float edge = std::clamp(std::min(k + 0.6f, (float)kRows - 0.4f - k), 0.0f, 1.0f);    // fading in and out at the ends
            if (edge <= 0) continue;
            const bool on = i == sel, is = i == soundtrack::playing();
            if (on) { marker(262, y - 7); rule(250, 1030, y + 18, kGrey, 0.5f * edge); }
            write(Sans, 21, t[(size_t)i].title, 290, y, on || is ? kInk : kGrey, Left, edge);
            if (i == 0 || t[(size_t)i].group != t[(size_t)i - 1].group) write(Sans, 15, t[(size_t)i].group, 830, y, kFaint, Mid, edge);
            write(Sans, 18, clock_text(t[(size_t)i].seconds), 1030, y, on ? kInk : kGrey, Right, edge);
            if (is) bars(1052, y + 1, !soundtrack::paused());
            if (edge > 0.5f) spot(250, y - step * 0.586f, 780, step, i, Yes);
        }
        const int p = soundtrack::playing();
        if (p >= 0 && p < (int)t.size()) {
            const float at = std::min(soundtrack::position(), t[(size_t)p].seconds), k = t[(size_t)p].seconds > 0 ? at / t[(size_t)p].seconds : 0;
            write(Sans, 17, (soundtrack::paused() ? "Paused: " : "Playing: ") + t[(size_t)p].title, 640, 588, kInk);
            rule(340, 940, 612, kGrey, 0.5f);
            stroke(340, 612.5f, 340 + 600 * k, 612.5f, 2, kInk, 0.85f);
            disc(340 + 600 * k, 612.5f, 4, kInk, 0.9f);
            write(Sans, 14, clock_text(at), 326, 617, kGrey, Right);
            write(Sans, 14, clock_text(t[(size_t)p].seconds), 954, 617, kGrey, Left);
        } else {
            paragraph(16, "The game's music, played from your own disc. Each piece goes round twice, as on an album, then the next one follows. Left and right skip ten seconds.", 640, 590, 860, 22, kGrey);
        }
    }
    button("B", "Esc", "Save", hx, hy, No);
    if (soundtrack::playing() >= 0) button("X", "R", "Stop", hx, hy, Reset);
    if (!t.empty()) button("A", "Enter", sel == soundtrack::playing() ? (soundtrack::paused() ? "Resume" : "Pause") : "Play", hx, hy, Yes);
    button("RB", "E", "Next page", hx, hy, Next);
    button("LB", "Q", "Previous", hx, hy, Before);
}
void draw_page() {
    float hx = 1216;
    const float hy = 676;
    switch (screen) {
    case Title: {
        const float w = text(Serif, 34, "THE LAST STORY", 1).w;
        write(Serif, 34, "THE LAST STORY", 640, 316, kGrey, Mid, 1, 1);
        rule(640 - w / 2 - 40, 640 + w / 2 + 40, 332, kGrey, 0.5f);
        write(Serif, 78, "SETUP", 640, 396, kInk, Mid, 1, 5);
        push(640, 512, "PUSH");
#ifdef _WIN32
        write(Sans, 14, "An unofficial PC port. It needs your own USA or European disc.", 640, 640, kGrey);
#else
        write(Sans, 14, "An unofficial port. It needs your own USA or European disc. Linux and Steam Deck version: experimental.", 640, 640, kGrey);
#endif
        write(Sans, 14, hd_ready() ? "HD textures (Beta) by Matrix2525 (The Last Story HD GUI+)" : "HD texture support (Beta) made with The Last Story HD GUI+ by Matrix2525", 640, 664, kGrey);
        spot(0, 0, 1280, 720, 0);
        break;
    }
    case Menu: {
        heading("Setup");
        const auto m = menu();
        const float step = m.size() > 6 ? 64 : 74, y0 = 392 - step * (float)(m.size() - 1) / 2;     // (seven lines: closer together)
        for (size_t i = 0; i < m.size(); ++i) {
            const float y = y0 + step * (float)i;
            const bool on = (int)i == sel;
            const float w = write(Serif, 34, m[i].name, 640, y, on ? kInk : kGrey);
            if (on) { marker(640 - w / 2 - 30, y - 10); write(Sans, 14, m[i].note, 640, y + 22, kGrey); }
            spot(340, y - step / 2 - 1, 600, step, (int)i);
        }
        button("A", "Enter", "Select", hx, hy, Yes);
        button("B", "Esc", "Back", hx, hy, No);
        break;
    }
    case Pack: case Fetch: {
        heading(screen == Pack ? "Texture pack (Beta)" : "UHD texture pack (Beta)");
        {                                            // pictures, one behind the other
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            for (int k = 2; k >= 0; --k) {
                const float x = 580 + 26.0f * (float)k - 26, y = 262 - 20.0f * (float)k + 20;
                const SDL_FRect in{OX + x * S, OY + y * S, 120 * S, 90 * S}, out{in.x - 2 * S, in.y - 2 * S, in.w + 4 * S, in.h + 4 * S};
                SDL_SetRenderDrawColor(ren, kGrey.r, kGrey.g, kGrey.b, (Uint8)((k ? 110 : 200) * page));
                SDL_RenderFillRect(ren, &out);
                SDL_SetRenderDrawColor(ren, 226, 226, 226, (Uint8)(255 * page));
                SDL_RenderFillRect(ren, &in);
            }
            ring(614, 327, 24 + 1.5f * (float)std::sin(now * 1.6), 1.5f, kGrey, 0.6f); disc(614, 327, 7, kGrey, 0.6f);
        }
        if (screen == Pack) {
            static const char* const names[] = {"Get the UHD pack", "Choose a folder"};
            static const char* const notes[] = {"Opens its page on the Dolphin forum. SETUP does the rest once you have downloaded it.", "A pack made for Dolphin that you have already, or drop it on this window"};
            for (int i = 0; i < 2; ++i) {
                const float y = 462 + 74 * (float)i;
                const bool on = i == sel;
                const float w = write(Serif, 34, names[i], 640, y, on ? kInk : kGrey);
                if (on) { marker(640 - w / 2 - 30, y - 10); write(Sans, 14, notes[i], 640, y + 22, kGrey); }
                spot(340, y - 38, 600, 74, i);
            }
            paragraph(14, "The DDS version, for the USA disc or for all regions. Very large packs need a fast drive and a graphics card with plenty of memory.", 640, 612, 700, 21, kGrey);
            button("A", "Enter", "Select", hx, hy, Yes);
            button("B", "Esc", "Back", hx, hy, No);
            break;
        }
        bool before = false;
        const std::string f = found_pack(before);
        const uint64_t coming = watch ? watch->coming.load() : 0;
        if (!f.empty() && before) {
            paragraph(20, "A pack is in your Downloads folder already: " + short_name(f), 640, 452, 700, 29, kInk);
            paragraph(15, "Add it, or open the pack's page for another one.", 640, 526, 640, 22, kGrey);
        } else {
            paragraph(20, watch && watch->png ? "That download has PNG pictures. The port needs the DDS version: please take that one."
                                              : "Download the pack in your browser, the DDS version, and leave SETUP open.", 640, 452, 640, 29, kInk);
            paragraph(15, "Once it is in your Downloads folder, SETUP unpacks it into its own folder and switches it on. If you save it elsewhere, choose the file here or drop it on this window.", 640, 526, 640, 22, kGrey);
            write(Sans, 15, coming ? "Downloading: " + size_text(coming) + " so far" : watch && watch->stuck ? "A file has arrived that can't be read yet. Is it complete, with all its parts?" : "Waiting for the download", 640, 612, kInk, Mid, 0.65f + 0.35f * (float)std::sin(now * 2.2));
        }
        button("A", "Enter", !f.empty() && before ? "Add it" : "Choose file", hx, hy, Yes);
        button("X", "R", "Open the page", hx, hy, Reset);
        button("B", "Esc", "Back", hx, hy, No);
        break;
    }
    case Disc: case Undub: {
        const bool d = screen == Disc;
        heading(d ? "Your disc" : "Japanese voices");
        {
            ring(640, 318, 74, 2, kGrey, 0.8f); ring(640, 318, 70, 1, kGrey, 0.4f);        // a disc
            ring(640, 318, 24, 1.5f, kGrey, 0.8f); ring(640, 318, 9, 1.5f, kGrey, 0.8f);
            ring(640, 318, 48, 14, kWhite, 0.35f + 0.15f * (float)std::sin(now * 1.6));
        }
        paragraph(20, d ? "Choose the image of your own The Last Story disc, or drop it on this window."
                        : "Unpack the undub patch v1.2, then choose its folder, or drop it on this window.", 640, 452, 640, 29, kInk);
        paragraph(15, d ? "USA or European version, as a .wbfs, .iso or .rvz file. It is unpacked once, into about 5 GB next to this program. Your file is not changed."
                        : "The folder has \"PatchIt!\" and \"data\" in it. This takes about 2.5 GB. English stays one switch away.", 640, 526, 640, 22, kGrey);
        spot(400, 220, 480, 330, 0);
        button("A", "Enter", d ? "Choose file" : "Choose folder", hx, hy, Yes);
        button("B", "Esc", "Back", hx, hy, No);
        break;
    }
    case Working: {
        heading(working);
        const float k = job ? job->done.load() : 1;
        ring(640, 372, 96, 1.5f, kGrey, 0.35f);
        ring(640, 372, 96, 5, kInk, 0.9f, k);
        for (int i = 0; i < 2; ++i) { const float t = (float)std::fmod(now / 3 + i * 0.5, 1.0); ring(640, 372, 100 + 46 * t, 2, kWhite, 0.9f * (1 - t) * std::min(1.0f, t * 6)); }
        write(Serif, 52, std::to_string((int)(k * 100)) + "%", 640, 389, kInk);
        paragraph(15, job && job->stop ? "Stopping..." : work == Building ? "SETUP turns your disc's program into one for this PC. This takes a few minutes, once. You can use your PC meanwhile."
                                                       : "This takes a few minutes, once. You can use your PC meanwhile.", 640, 552, 700, 22, kGrey);
        button("B", "Esc", "Stop", hx, hy, No);
        break;
    }
    case Options: {
        const bool many = kPages.size() > 6;         // (seven: a little smaller, to stay apart)
        const float each = many ? 160 : 170, x0 = 640 - each * (float)(kPages.size() - 1) / 2;
        for (size_t i = 0; i < kPages.size(); ++i) {
            const float x = x0 + each * (float)i;
            const bool on = (int)i == tab_next;
            write(Serif, many ? 28 : 32, kPages[i], x, 112, on ? kInk : kFaint);
            if (on) rule(x - 76, x + 76, 126, kInk, 0.9f);
            spot(x - each / 2, 76, each, 60, 100 + (int)i);
        }
        const float was = page;
        page *= ease(tab_turning > 0 ? tab_turning : 1 + tab_turning);
        if (tab == soundtrack_tab()) { draw_soundtrack(); page = was; break; }
        const auto r = rows();
        const float y0 = 214, step = r.size() > 7 ? 348.0f / (float)(r.size() - 1) : 58;     // (more than 7 rows: closer together)
        static Rate rate;                            // (looked at once a second: the window can move, the rate be changed)
        static double looked = -1;
        if (looked < 0 || now - looked >= 1) { rate = screen_rate(); looked = now; }
        for (size_t i = 0; i < r.size(); ++i) {
            const float y = y0 + step * (float)i;
            const bool on = (int)i == sel, off = !offered(*r[i], settings.get(r[i]->name));
            std::string v = settings.get(r[i]->name), shown = v;
            for (const Choice& c : r[i]->choices) if (!SDL_strcasecmp(c.value, v.c_str())) shown = c.shown;
            const bool rec = on && recording.setting == r[i]->name;
            if (rec) shown = recording.held.empty() ? "..." : pad_text([] { std::string t; for (const auto& b : recording.held) t += (t.empty() ? "" : "+") + b; return t; }());
            else if (r[i]->pad && shown == v) shown = pad_text(v);
            if (!std::strcmp(r[i]->name, "FPS") && shown == "Automatic") shown = rate.fast() ? "Automatic (120)" : "Automatic (60)";
            if (on) { marker(262, y - 7); rule(250, 1030, y + 18, kGrey, 0.5f); }
            write(Sans, 21, r[i]->title, 290, y, on ? kInk : kGrey, Left);
            write(Sans, 21, off ? "Off" : shown, 830, y, off ? kFaint : on ? kInk : kGrey);
            if (on && !off && !rec) {                        // at the same place for all but the long ones
                const float half = std::max(178.0f, text(Sans, 21, shown, 0).w / 2 + 24);
                write(Sans, 24, "<", 830 - half, y + 1, kGrey); write(Sans, 24, ">", 830 + half, y + 1, kGrey);
            }
            spot(250, y - step * 0.586f, 780, step, (int)i, None);
            spot(620, y - step * 0.586f, 90, step, (int)i, Less);
            spot(710, y - step * 0.586f, 320, step, (int)i, More);
        }
        if (!recording.setting.empty()) {
            if (now > recording.until) recording = {};
            else paragraph(16, recording.hint, 640, 600, 860, 22, kInk);
        } else if (sel < (int)r.size()) paragraph(16, r[(size_t)sel]->help + (std::strcmp(r[(size_t)sel]->name, "FPS") ? "" : rate_help(rate)), 640, 600, 860, 22, kGrey);
        page = was;
        button("B", "Esc", "Save", hx, hy, No);
        button("X", "R", "Defaults", hx, hy, Reset);
        button("RB", "E", "Next page", hx, hy, Next);
        button("LB", "Q", "Previous", hx, hy, Before);
        break;
    }
    case Retro: {
        heading("RetroAchievements");
        const bool in = account.signed_in();
        auto row = [&](int i, const std::string& name, const std::string& value, bool field) {
            const float y = 252 + 62 * (float)i;
            const bool on = i == sel;
            if (on) { marker(262, y - 7); rule(250, 1030, y + 18, kGrey, 0.5f); }
            write(Sans, 21, name, 290, y, on ? kInk : kGrey, Left);
            if (field) {                             // what is typed, with a caret where it goes on
                const bool caret = on && typing() && std::fmod(now, 1.0) < 0.6;
                const float w = write(Sans, 21, value, 560, y, on ? kInk : kGrey, Left);
                if (caret) stroke(560 + w + 3, y - 19, 560 + w + 3, y + 4, 1.5f, kInk, 0.9f);
                rule(550, 1010, y + 10, kFaint, on ? 0.9f : 0.5f);
            } else if (!value.empty()) {
                write(Sans, 21, value, 830, y, on ? kInk : kGrey);
                if (on) { write(Sans, 24, "<", 830 - 110, y + 1, kGrey); write(Sans, 24, ">", 830 + 110, y + 1, kGrey); }
            }
            spot(250, y - 36, 780, 62, i, field ? None : Yes);
        };
        std::string status, more;
        if (!in) {
            row(0, "Name", retro_name, true);
            row(1, "Password", std::string(retro_password.size(), '*'), true);
            row(2, retro_doing == SigningIn ? "Signing in..." : "Sign in", "", false);
            status = "Sign in with your retroachievements.org account. Only a login token is kept, in retroachievements.txt beside this program: never your password.";
        } else {
            row(0, "RetroAchievements", settings.get("RA") == "1" ? "On" : "Off", false);
            row(1, "Unlock messages", settings.get("RA_MESSAGES") == "1" ? "On" : "Off", false);
            row(2, "Sign out " + account.user, "", false);
            status = "Signed in as " + account.user + ". ";
            if (retro_hashing) status += "Reading your disc...";
            else if (retro_hash.empty()) status += "Your disc has no fingerprint yet: choose your disc image (X) so RetroAchievements can tell which one it is. It is only read, not unpacked again.";
            else if (retro_doing == LookingUp) status += "Asking RetroAchievements about your disc...";
            else if (retro_known == 1) status += "RetroAchievements knows your disc: The Last Story's achievements are there as you play.";
            else if (retro_known == 0) status += "RetroAchievements does not know this copy of the disc. Achievements need a full dump (.iso or .rvz): most .wbfs files leave out the disc's update data, which RetroAchievements goes by.";
        }
        if (!retro_problem.empty()) paragraph(17, retro_problem, 640, 470, 860, 24, kInk);
        paragraph(16, status, 640, 530, 860, 22, kGrey);
        paragraph(14, "Casual mode only, as RetroAchievements asks of ports like this one: no hardcore unlocks and no leaderboards. Save states and cheats don't stop them. Achievements are off with the frame rate \"60 by the game\". Problems with them belong on this port's GitHub page, not RetroAchievements'.", 640, 612, 900, 20, kFaint);
        button("A", "Enter", in ? "Select" : sel < 2 ? "Next" : "Sign in", hx, hy, Yes);
        button("B", "Esc", "Back", hx, hy, No);
        if (in) button("X", "R", "Choose disc", hx, hy, Reset);
        break;
    }
    case Achieve: {
        heading("Achievements");
        auto row = [&](int i, const std::string& name, const std::string& value) {
            const float y = 196 + 44 * (float)i;
            const bool on = i == sel;
            if (on) { marker(262, y - 7); rule(250, 1030, y + 14, kGrey, 0.5f); }
            write(Sans, 20, name, 290, y, on ? kInk : kGrey, Left);
            write(Sans, 20, value, 830, y, on ? kInk : kGrey);
            if (on && (value == "On" || value == "Off")) { write(Sans, 24, "<", 830 - 90, y + 1, kGrey); write(Sans, 24, ">", 830 + 90, y + 1, kGrey); }
            spot(250, y - 30, 780, 44, i, Yes);
        };
        const bool ach_on = settings.get("ACHIEVEMENTS") == "1";
        row(0, "Achievements", ach_on ? "On" : "Off");
        row(1, "Messages in the game", settings.get("ACH_MESSAGES") == "1" ? "On" : "Off");
        row(2, "RetroAchievements (optional)", account.signed_in() ? (settings.get("RA") == "1" ? "Signed in" : "Switched off") : "Not signed in");
        const int n = unlocked_count();
        write(Sans, 15, std::to_string(n) + " of " + std::to_string(kAchievementCount) + " unlocked on this PC", 640, 352, kGrey);
        for (int k = 0; k < kAchShown && ach_top + k < kAchievementCount; ++k) {
            const int i = ach_top + k;
            const Achievement& a = kAchievements[i];
            const float y = 392 + 38 * (float)k;
            const bool on = kAchRows + i == sel;
            auto it = kept.unlocked.find(a.id);
            const bool got = it != kept.unlocked.end();
            if (on) { marker(262, y - 6); rule(250, 1030, y + 12, kGrey, 0.5f); }
            write(Sans, 18, a.name, 290, y, got ? kInk : kFaint, Left);
            write(Sans, 15, a.how, 520, y, got ? kGrey : kFaint, Left);
            std::string right = got ? it->second.substr(0, 10) : "";
            if (!got && a.kind == AchKind::Count) {
                auto c = kept.counts.find(a.counter);
                const uint64_t have = c == kept.counts.end() ? 0 : c->second;
                if (a.value > 1) right = std::to_string(std::min<uint64_t>(have, a.value)) + " / " + std::to_string(a.value);
            }
            if (!got && a.kind == AchKind::Hours) {
                auto c = kept.counts.find("seconds");
                const uint64_t h = c == kept.counts.end() ? 0 : c->second / 3600;
                right = std::to_string(std::min<uint64_t>(h, a.value)) + " / " + std::to_string(a.value) + " h";
            }
            write(Sans, 15, right, 1020, y, got ? kGrey : kFaint, Right);
            spot(250, y - 26, 780, 38, kAchRows + i, None);
        }
        if (ach_top > 0) write(Sans, 18, "^", 1040, 392, kFaint);
        if (ach_top + kAchShown < kAchievementCount) write(Sans, 18, "v", 1040, 392 + 38 * (kAchShown - 1), kFaint);
        paragraph(14, ach_on ? "Kept in achievements.txt beside this program: no account, nothing sent anywhere. Loading a later save counts the story you have already played. Nothing unlocks while a cheat is on."
                             : "Switched off: the game leaves achievements.txt as it is.", 640, 632, 900, 20, kFaint);
        button("A", "Enter", sel < kAchRows ? "Select" : "OK", hx, hy, Yes);
        button("B", "Esc", "Back", hx, hy, No);
        break;
    }
    case Message:
        heading(message_title);
        paragraph(20, message, 640, 330, 720, 31, kInk);
        push(640, 536, "OK");
        spot(0, 160, 1280, 560, 0);
        break;
    case Leaving: {                                  // empty, as the title screen at first; a note if it takes long
        const float was = page;
        page = std::min(page, note);
        if (page > 0) {
            for (int i = 0; i < 2; ++i) { const float t = (float)std::fmod(now / 2.4 + i * 0.5, 1.0); ring(640, 512, 6 + 26 * t, 2.2f, kWhite, 0.95f * (1 - t) * std::min(1.0f, t * 6)); }
            disc(640, 512, 5, kGrey, 0.85f);
            write(Sans, 15, preparing ? "Preparing the picture for this PC, once: " + std::to_string(std::min(effects.done, effects.total)) + " of " + std::to_string(effects.total)
                                      : std::string("Getting ready. The first start takes longer."), 640, 580, kGrey);
        }
        page = was;
        spot(0, 0, 1280, 720, 0);
        break;
    }
    default: break;
    }
}

// ---- into the game -----------------------------------------------------------------------------
void leave() {
    if (!game) {
        if (!starts) {                               // a breath of silence on the empty page first
            if (quiet_at <= 0 || loud > 0) quiet_at = now;
            if (now - quiet_at < 1) return;
            // The effects first, else the game builds them during its first load. Two minutes at the most.
            preparing = effects.building() && now - quiet_at < 120;
            note = preparing ? std::min(note + 0.03f, 1.0f) : note - 0.04f;
            if (preparing || note > 0) return;
            effects.stop();
            note = 0;
            quiet_at = 0;
        }
        std::string why;
        ::Window at{};
        at.fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) || settings.get("FULLSCREEN") == "1";
        SDL_GetWindowPosition(window, &at.x, &at.y);
        SDL_GetWindowSize(window, &at.w, &at.h);
        at.fast = screen_rate().fast();
        game = start_game(settings, at, why);
        if (!game) { starts = 0; return say("Not started", why, Menu); }
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);         // the pad is the game's now
        SDL_SetWindowAlwaysOnTop(window, true);      // the game's window opens behind this one
        left_at = now;
        if (!starts++) note = 0;
    }
    int code = 0;
    if (has_ended(game, code)) {
        forget(game);
        game = nullptr;
        starts = 0;
        SDL_SetWindowAlwaysOnTop(window, false);
        SDL_SetWindowOpacity(window, 1);
        if (screen == Playing) SDL_ShowWindow(window);
        if (code == 0) { quit = true; return; }
        SDL_InitSubSystem(SDL_INIT_GAMEPAD);
        screen = Leaving;
        page = 0;
        say("The game stopped", "It ended with an error (" + std::to_string(code) + "). What it said is in log.txt, next to this program. Please send that file.", Menu);
        return;
    }
    if (screen == Playing) return;
    // Now and then the game stops dead in its first frames. Its log, which gets lines every second, goes
    // quiet then: it is started again.
    static double heard = 0, looked = 0;
    static uint64_t size = 0;
    if (heard < left_at) heard = left_at;
    if (now - looked > 1) {
        looked = now;
        if (const uint64_t n = game_said(); n != size) { size = n; heard = now; }
        if (now - heard > 45 && starts < 4) {
            stop_program(game);
            game = nullptr;
            keep_log(starts);
            return;                                  // the next frame starts it
        }
    }
    static double up = 0;
    dissolving = up > 0;
    if (up <= 0 && (game_showing() || uncover || now - left_at > 180)) up = now;
    note = up > 0 ? note - 0.08f : std::max(note, std::clamp((float)(now - left_at - 4), 0.0f, 1.0f));
    if (up > 0) {
        const float k = (float)std::clamp((now - up - 0.25) / 2.2, 0.0, 1.0);
        SDL_SetWindowOpacity(window, 1 - k * k * (3 - 2 * k));
        if (k >= 1) { SDL_SetWindowAlwaysOnTop(window, false); SDL_HideWindow(window); screen = Playing; up = 0; uncover = false; starts = 0; }
    }
}

void measure() {
    int w, h;
    SDL_GetRenderOutputSize(ren, &w, &h);
    W = (float)std::max(w, 16); H = (float)std::max(h, 16);
    S = std::min(W / 1280, H / 720);
    OX = (W - 1280 * S) / 2; OY = (H - 720 * S) / 2;
    make_paper();
}
void mouse(float mx, float my, bool click) {
    device = Keys;
    const float d = SDL_GetWindowPixelDensity(window), x = (mx * d - OX) / S, y = (my * d - OY) / S;
    const Spot* hit = nullptr;
    for (const Spot& s : spots) if (x >= s.r.x && x < s.r.x + s.r.w && y >= s.r.y && y < s.r.y + s.r.h) hit = &s;    // the last drawn wins
    if (!hit || turning > 0) return;
    const Spot s = *hit;
    if (s.item >= 100) { if (click) turn_tab(s.item - 100); return; }
    if (screen == Options && s.item >= 0 && tab_turning > 0) return;
    if (s.item >= 0) sel = s.item;
    if (click) act(s.act);
}
// While buttons are recorded, the pad's go there and nowhere else. True: the event was for that.
bool record_event(const SDL_Event& e) {
    if (recording.setting.empty()) return false;
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (const char* n = SDL_GetGamepadStringForButton((SDL_GamepadButton)e.gbutton.button)) recorded(n, e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            if (e.gaxis.value > 16000 || e.gaxis.value < 9000) recorded(e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? "lefttrigger" : "righttrigger", e.gaxis.value > 16000);
        }
        return true;
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_MOUSE_BUTTON_DOWN: recording = {}; return true;
    default: return false;
    }
}
void event(const SDL_Event& e) {
    static int held_x, held_y;
    if (record_event(e)) return;
    switch (e.type) {
    case SDL_EVENT_QUIT: quit = true; break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (screen != Leaving && screen != Playing) quit = true;
        break;
    case SDL_EVENT_GAMEPAD_ADDED: SDL_OpenGamepad(e.gdevice.which); break;
    case SDL_EVENT_MOUSE_MOTION: mouse(e.motion.x, e.motion.y, false); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e.button.button == SDL_BUTTON_LEFT) mouse(e.button.x, e.button.y, true); break;
    case SDL_EVENT_MOUSE_WHEEL: if (screen == Options && e.wheel.y != 0) act(e.wheel.y > 0 ? Up : Down); break;
    case SDL_EVENT_DROP_FILE: if (e.drop.data && turning <= 0) take(e.drop.data); break;
    case SDL_EVENT_TEXT_INPUT:
        if (typing() && e.text.text) {
            std::string& to = sel == 0 ? retro_name : retro_password;
            for (const char* c = e.text.text; *c; ++c) if ((unsigned char)*c >= 32 && to.size() < 128) to += *c;
            retro_problem.clear();
        }
        break;
    case SDL_EVENT_KEY_DOWN:
        device = Keys;
        if (typing()) {                              // the letters are the name's or the password's, not shortcuts
            std::string& to = sel == 0 ? retro_name : retro_password;
            if (e.key.key == SDLK_BACKSPACE) { while (!to.empty() && ((unsigned char)to.back() & 0xC0) == 0x80) to.pop_back(); if (!to.empty()) to.pop_back(); }
            else if (e.key.key == SDLK_V && (e.key.mod & SDL_KMOD_CTRL)) {
                if (char* t = SDL_GetClipboardText()) { for (const char* c = t; *c; ++c) if ((unsigned char)*c >= 32) to += *c; SDL_free(t); }
            }
            else if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) { if (!e.key.repeat) act(Yes); }
            else if (e.key.key == SDLK_TAB || e.key.key == SDLK_DOWN) act(Down);
            else if (e.key.key == SDLK_UP) act(Up);
            else if (e.key.key == SDLK_ESCAPE && !e.key.repeat) act(No);
            break;
        }
        switch (e.key.key) {
        case SDLK_UP: act(Up); break;
        case SDLK_DOWN: act(Down); break;
        case SDLK_LEFT: act(Less); break;
        case SDLK_RIGHT: act(More); break;
        case SDLK_RETURN: case SDLK_SPACE:
            if (e.key.repeat) break;
            if (e.key.mod & SDL_KMOD_ALT) SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)); else act(Yes);
            break;
        case SDLK_ESCAPE: case SDLK_BACKSPACE: if (!e.key.repeat) act(No); break;
        case SDLK_Q: act(Before); break;
        case SDLK_E: act(Next); break;
        case SDLK_R: act(Reset); break;
        case SDLK_M: if (!e.key.repeat) act(Music); break;
        case SDLK_F11: SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN)); break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        device = Pad;
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_START: act(Yes); break;
        case SDL_GAMEPAD_BUTTON_EAST: act(No); break;
        case SDL_GAMEPAD_BUTTON_WEST: act(Reset); break;
        case SDL_GAMEPAD_BUTTON_NORTH: act(Music); break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: act(Before); break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: act(Next); break;
        case SDL_GAMEPAD_BUTTON_DPAD_UP: act(Up); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: act(Down); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: act(Less); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: act(More); break;
        default: break;
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {     // as the bumpers
            static bool down[2];
            const bool right = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
            const bool to = e.gaxis.value > (down[right] ? 9000 : 16000);
            if (to && !down[right]) { device = Pad; act(right ? Next : Before); }
            down[right] = to;
            break;
        }
        const bool x = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX, y = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY;
        if (!x && !y) break;
        int& held = x ? held_x : held_y;
        const int to = e.gaxis.value > 18000 ? 1 : e.gaxis.value < -18000 ? -1 : std::abs(e.gaxis.value) < 9000 ? 0 : held;
        if (to && to != held) { device = Pad; act(x ? (to > 0 ? More : Less) : to > 0 ? Down : Up); }
        held = to;
        break;
    }
    default: break;
    }
}

// For trying it without a player: SETUP_SCRIPT is "seconds:key ..." (names as SDL has them, a file to
// drop, or text to type), and SETUP_SHOTS a folder that gets a picture just before each of them.
void read_script() {
    if (const char* s = SDL_getenv("SETUP_SCRIPT"))
        for (std::string all = std::string(s) + ";", l; !all.empty(); all.erase(0, all.find(';') + 1))
            if (l = all.substr(0, all.find(';')); l.find(':') != std::string::npos) script.push_back({SDL_atof(l.c_str()), l.substr(l.find(':') + 1)});
}
void run_script() {
    if (script.empty() || now < script[0].at) return;
    static int n;
    if (const char* dir = SDL_getenv("SETUP_SHOTS"); dir && W > 16)
        if (SDL_Surface* s = SDL_RenderReadPixels(ren, nullptr)) { SDL_SaveBMP(s, (std::string(dir) + "/" + std::to_string(100 + n++) + ".bmp").c_str()); SDL_DestroySurface(s); }
    const std::string k = script[0].key;
    script.erase(script.begin());
    SDL_Event e{};
    if (k == "quit") { quit = true; return; }
    if (k.starts_with("pad")) { e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN; e.gbutton.button = (Uint8)SDL_GetGamepadButtonFromString(k.c_str() + 3); event(e); }
    else if (k.starts_with("unpad")) { e.type = SDL_EVENT_GAMEPAD_BUTTON_UP; e.gbutton.button = (Uint8)SDL_GetGamepadButtonFromString(k.c_str() + 5); event(e); }
    else if (k.starts_with("drop")) { e.type = SDL_EVENT_DROP_FILE; e.drop.data = k.c_str() + 4; event(e); }
    else if (k.starts_with("text")) { e.type = SDL_EVENT_TEXT_INPUT; e.text.text = k.c_str() + 4; event(e); }
    else if (const SDL_Keycode c = SDL_GetKeyFromName(k.c_str())) { e.type = SDL_EVENT_KEY_DOWN; e.key.key = c; event(e); }
}
}  // namespace

int main(int argc, char** argv) {
    if (const char* base = SDL_GetBasePath()) {      // its own folder, wherever it is started from
        std::error_code e;
        std::filesystem::current_path(std::filesystem::path((const char8_t*)base), e);
    }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
    SDL_SetAppMetadata("The Last Story SETUP", kVersion, "laststory-native");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SETUP", SDL_GetError(), nullptr); return 1; }
    settings.load();
    account.load();
    if (const char* h = SDL_getenv("SETUP_RA_HOST"); h && *h) rc_api_set_host(h);      // (another server, for tests)
    effects.start_building(settings);
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    if (settings.get("FULLSCREEN") == "1") flags |= SDL_WINDOW_FULLSCREEN;
    if (!SDL_CreateWindowAndRenderer("The Last Story", 1280, 720, flags, &window, &ren)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SETUP", SDL_GetError(), nullptr);
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 640, 360);
#ifndef _WIN32                                       // (Windows takes the program's own, from icon.rc)
    if (SDL_Surface* icon = SDL_LoadBMP("bin/icon.bmp")) { SDL_SetWindowIcon(window, icon); SDL_DestroySurface(icon); }
#endif
    if (!SDL_SetRenderVSync(ren, 1)) SDL_Log("no vsync: %s", SDL_GetError());
    stbtt_InitFont(&fonts[Serif], setup_serif, 0);
    stbtt_InitFont(&fonts[Sans], setup_sans, 0);
    make_shapes();
    make_motes();
    measure();
    start_music();
    read_script();
    SDL_ShowWindow(window);
    if (argc > 1) { screen = Disc; take(argv[1]); }  // a disc image dropped on the program itself

    double last = 0;
    float white = 1, opening = 0;                    // it starts from white, then the empty page, then its words
    while (!quit) {
        const Uint64 t0 = SDL_GetTicksNS();
        now = (double)t0 / 1e9;
        const float gone = (float)(now - last), dt = std::min(gone, 0.1f);
        last = now;
        for (SDL_Event e; SDL_PollEvent(&e);) event(e);
        run_script();
        {
            std::string f;
            { const std::lock_guard<std::mutex> l(picked_lock); f.swap(picked); }
            if (!f.empty()) take(f);
        }
        if (turning > 0 && (turning -= dt / (next == Leaving ? 2.4f : 1.3f)) <= 0) { screen = next; sel = next_sel; turning = -1; opening = 1; spots.clear(); }
        else if (turning < 0) turning = std::min(0.0f, turning + dt / 0.9f);
        if (tab_turning > 0 && (tab_turning -= dt / 0.9f) <= 0) {
            tab = tab_next; sel = 0; tab_turning = -1;
            if (tab == soundtrack_tab()) { soundtrack::look(); sel = std::max(0, soundtrack::playing()); track_top = std::clamp((float)sel - 3, 0.0f, std::max(0.0f, (float)soundtrack::tracks().size() - 7)); }
        }
        else if (tab_turning < 0) tab_turning = std::min(0.0f, tab_turning + dt / 0.7f);
        opening = std::min(1.0f, opening + dt / 3.2f);                                // the first third of it empty
        page = ease(turning > 0 ? turning : 1 + turning) * ease(std::clamp(opening * 1.5f - 0.5f, 0.0f, 1.0f));
        if (screen == Working && turning == 0 && job && job->finished) {
            job->thread.join();
            const bool stopped = job->stop;
            const std::string why = job->problem;
            const size_t count = job->count;
            const bool unpacked = job->unpacked;
            job.reset();
            if (!why.empty()) say("That did not work", why, work == Unpacking ? Disc : work == Building ? Menu : work == Textures ? Pack : Undub);
            else if (stopped) turn(Menu);
            else if (work == Unpacking && !program_ready()) start_build();
            else {
                if (work == Building) { effects.stop(); effects.begun = false; effects.start_building(settings); SDL_FlashWindow(window, SDL_FLASH_UNTIL_FOCUSED); }
                if (work == Voices) { settings.values["UNDUB"] = "1"; settings.save(); }
                if (work == Textures) {
                    settings.values["HDTEX"] = "own";
                    settings.save();
                    say("Added", "Your texture pack is switched on: " + std::to_string(count) + " pictures. The settings, under Picture, switch it off and on." + (unpacked ? " The downloaded file is not needed any more." : ""), Menu);
                    SDL_FlashWindow(window, SDL_FLASH_UNTIL_FOCUSED);
                } else turn(Menu);
            }
        }
        if (screen == Fetch && turning == 0 && watch && watch->looked) {
            bool before = false;
            const std::string f = found_pack(before);
            if (!f.empty() && !before) { SDL_FlashWindow(window, SDL_FLASH_BRIEFLY); take(f); }
            else if (f.empty() && !page_opened) open_page();
        }
        if (watch && screen != Fetch && screen != Pack) watch.reset();
        {                                            // the chosen line follows the music on to the next piece
            const int p = soundtrack::playing();
            soundtrack::tick(dt);
            if (p >= 0 && soundtrack::playing() == p + 1 && sel == p && screen == Options && tab == soundtrack_tab()) sel = p + 1;
        }
        if (retro_ask.state == RetroAsk::Done) retro_answered();
        {
            static bool hashing = false;             // a disc named on the page: asked about once it is read
            std::string later;
            { const std::lock_guard<std::mutex> l(retro_lock); later.swap(retro_later); }
            if (!later.empty()) retro_problem = later;
            if (hashing && !retro_hashing) { if (hash_thread.joinable()) hash_thread.join(); if (later.empty()) { retro_problem.clear(); retro_look_up(); } }
            hashing = retro_hashing;
        }
        {
            static bool text_on = false;             // the keyboard's letters (and the screen keyboard, where there is one)
            if (typing() != text_on) { text_on = typing(); if (text_on) SDL_StartTextInput(window); else SDL_StopTextInput(window); }
        }
        mix_music(gone);
        if (screen == Playing) { leave(); SDL_Delay(100); continue; }
        measure();
        spots.clear();
        backdrop(dt);
        draw_page();
        music_button();
        if (white > 0) {
            white = std::max(0.0f, white - dt / 1.6f);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 255, 255, 255, (Uint8)(255 * white));
            SDL_RenderFillRect(ren, nullptr);
        }
        SDL_RenderPresent(ren);
        if (screen == Leaving && turning == 0) leave();
        // While the game loads behind it, the processor is the game's: half the frames, or far fewer where
        // drawing is slow.
        const Uint64 took = SDL_GetTicksNS() - t0;
        if (game && !dissolving) SDL_DelayNS(took > 25000000 ? std::min<Uint64>(took * 8, 1000000000) : 33000000 - std::min<Uint64>(took, 32000000));
        else if (took < 4000000) SDL_DelayNS(8000000 - took);                       // without vsync
    }
    if (game) forget(game);
    job.reset();
    if (hash_thread.joinable()) hash_thread.join();
    SDL_Quit();
    return 0;
}

// The Last Story — the port's own layer over the wiikit runtime.
//
// Linked into wiiboot by tls.cmake; the functions it replaces are listed in
// tls-hooks.txt, which the recompiler takes with --hooks. What belongs here
// is what only this game needs.
#include "rt.h"
#include "state.h"
#include "video.h"
#include "icons.h"
#ifdef TLS_PORTABLE
#include "motion.h"
#include "model_motion.h"
#endif
#ifdef TLS_STATIC_GAME
#include "game_timing.h"
#include "gameplay_trace.h"
#include "benchmark.h"
#include "benchmark_event.h"
#include "benchmark_field.h"
#endif
void notice_paint(const std::string& text, int window_h, int& w, int& h, std::vector<uint8_t>& rgba);   // notice.cpp
void exitmenu_paint(int choice, int ww, int wh, MenuPicture& out, int language, const char* icons);     // exitmenu.cpp
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <set>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

// Half at 60 frames a second: what the recompiled code multiplies the engine's speed by (speed60.py).
double g_tls_speed = [] { const char* e = std::getenv("TLS_SLOWMO60"); return e && *e == '1' ? 0.5 : 1.0; }();
// Each patched read of the speed (speed60.py) asks here, by its address. TLS_SPEED_FULL="A-B,C,..."
// (hex) leaves those reads at the full speed; TLS_SPEEDLOG=file counts each site's reads by frame.
namespace speedsites {
std::vector<std::pair<uint32_t, uint32_t>> full = [] {
    std::vector<std::pair<uint32_t, uint32_t>> v;
    if (const char* e = std::getenv("TLS_SPEED_FULL"))
        for (const char* q = e; *q;) {
            char* x; uint32_t a = std::strtoul(q, &x, 16), b = a;
            if (*x == '-') b = std::strtoul(x + 1, &x, 16);
            if (x == q) break;
            v.push_back({a, b}); q = *x ? x + 1 : x;
        }
    return v;
}();
FILE* log = [] { const char* e = std::getenv("TLS_SPEEDLOG"); return e ? std::fopen(e, "w") : nullptr; }();
}
extern uint32_t g_update;
// 8013CB68's second multiply by the speed (speed60.py): TLS_UNSPEED=0 leaves it squared.
double tls_unspeed() {
#ifdef TLS_STATIC_GAME
    // The Android launcher sets the mode after loading the library.
    return 1.0 / g_tls_speed;
#else
    static const double k = [] { const char* e = std::getenv("TLS_UNSPEED"); return e && *e == '0' ? 1.0 : 1.0 / g_tls_speed; }();
    return k;
#endif
}
double tls_speed(uint32_t site) {
    if (speedsites::log) {
        static uint32_t last_site = 0, last_frame = ~0u;
        if (site != last_site || g_update != last_frame) {
            std::fprintf(speedsites::log, "%u %08X\n", g_update, site);
            last_site = site; last_frame = g_update;
        }
    }
    for (auto& r : speedsites::full) if (site >= r.first && site <= r.second) return 1.0;
    return g_tls_speed;
}

namespace {
}

// ---- frame counters at 60 (tools/counters60.py) ----
// Each site that steps a field by 1 or 2 in place calls this with its step.
// TLS_COUNTSURVEY=FILE: each site's hits, and in how many frames, written
// every 600 frames. TLS_COUNTERS60=FILE (site numbers, one a line): at 60
// frames a second those step only every other frame.
uint32_t g_update = 0;
uint32_t g_shape = 0;                                    // Model_DrawShapeMtx's shape, while it runs                                   // frames (atnGfx_SwapFrame)
namespace {
constexpr uint32_t kSites = 8192;
uint32_t site_hits[kSites], site_frames[kSites], site_last[kSites], site_first[kSites], site_zero[kSites], site_max[kSites], site_zero_last[kSites];
uint8_t site_halved[kSites];
const char* survey_file = std::getenv("TLS_COUNTSURVEY");
bool any_halved = [] {
    const char* f = std::getenv("TLS_COUNTERS60");
    if (!f) return false;
    std::ifstream in(f);
    uint32_t n, k = 0;
    while (in >> n) { if (n < kSites) { site_halved[n] = 1; ++k; } in.ignore(1 << 20, '\n'); }
    return k > 0;
}();
void survey_write() {
    FILE* f = std::fopen(survey_file, "w");
    if (!f) return;
    std::fprintf(f, "# frames %u\n", g_update);
    for (uint32_t i = 0; i < kSites; ++i)
        if (site_hits[i]) std::fprintf(f, "%u\t%u\t%u\t%u\t%u\t%u\t%u\n", i, site_hits[i], site_frames[i], site_first[i], site_last[i], site_zero[i], site_max[i]);
    std::fclose(f);
}
}  // namespace
uint32_t tls_count(uint32_t site, uint32_t step, uint32_t old) {
    if (site < kSites) {
        if (survey_file) {
            ++site_hits[site];
            // a tally counted up from 0 each frame, or a count kept across frames
            if (old == 0 && site_zero_last[site] != g_update) { site_zero_last[site] = g_update; ++site_zero[site]; }
            if ((int32_t)old > (int32_t)site_max[site]) site_max[site] = old;
            if (site_last[site] != g_update || !site_frames[site]) {
                if (!site_frames[site]) site_first[site] = g_update;
                site_last[site] = g_update;
                ++site_frames[site];
            }
        }
        if (any_halved && site_halved[site] && (g_update & 1)) return 0;
    }
    return step;
}
namespace {

// The engine's frame ring (atn_graphics_device.cpp): 5 x {FIFO wptr, 0, XFB,
// token}, +0x50 the last written (5: empty), +0x52 the next to leave.
constexpr uint32_t kRing = 0x807C6F68, kRingQueue = 0x807C6F60;
constexpr uint32_t kOSDisableInterrupts = 0x805F1E80, kOSRestoreInterrupts = 0x805F1EC0, kOSSleepThread = 0x805F5C70,
                   kOSWakeupThread = 0x805F5D60;
uint32_t ring_count() {
    uint32_t w = ld16(kRing + 0x50), r = ld16(kRing + 0x52);
    return w == 5 ? 0 : (w >= r ? w - r : w + 5 - r) + 1;
}

// TLS_GFXTRACE=1: the ring traced.
PPCFunc o_swap, o_bp, o_pre, o_post;
bool gfxtrace = std::getenv("TLS_GFXTRACE") != nullptr;
uint32_t traced = 0;
void ring(const char* what, PPCContext& c) {
    if (!gfxtrace || traced > 20000) return;
    traced++;
    uint32_t gd = ld32(c.r[13] - 0x67E0);
    rt_log("gfx: %-5s r3 %08X  ring w %u r %u  flags bp %u flip %u act %u  tok %u  xfb 78 %08X 7c %08X",
           what, c.r[3], ld16(kRing + 0x50), ld16(kRing + 0x52), ld8(c.r[13] - 0x67E7), ld8(c.r[13] - 0x67E6),
           ld8(c.r[13] - 0x67E8), ld16(c.r[13] - 0x67E4), gd ? ld32(gd + 0x78) : 0, gd ? ld32(gd + 0x7C) : 0);
}

// TLS_HITCH=1: frames that take more than 60 ms, and where the guest
// threads are once one is 50 ms old.
bool hitch_on = std::getenv("TLS_HITCH") != nullptr;
std::atomic<int64_t> swap_at{0};
std::atomic<uint32_t> swaps{0};
int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
void hitch_watch() {
    uint32_t seen = 0;
    bool told = false;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        uint32_t n = swaps.load();
        if (n != seen) { seen = n; told = false; continue; }
        if (!n || told || now_us() - swap_at.load() < 50000) continue;
        told = true;
        rt_log("hitch: frame %u late (%.3f s)", n, os_tb_now() / 60750000.0);
        os_report_running(14);
    }
}

// The frame's end. The engine queues the frame and goes on while at most
// one is queued: the CPU a frame ahead, the GP held at the queued frame's
// end (its breakpoint) until the picture before it has been on screen.
// wiikit's GP keeps up with the CPU, so it waits at that breakpoint through
// most of the next frame, and so does everything the CPU asks of it then: a
// character's equipment textures are composed by the GP mid-frame, each
// with a GXDrawDone, which waited for the flip, up to 33 ms; a character
// came in with a stall of 80-130 ms, sound included. The CPU goes on here
// once the ring is empty: its next frame's commands meet no breakpoint.
// (TLS_AHEAD=1: the engine's own rule, a frame ahead.)
bool ahead = std::getenv("TLS_AHEAD") != nullptr;

// The frame rate. The engine steps by frames, 30 a second: its settings hold
// a rate (+0x30 of the object at -0x6618(r13)), but only gravity reads it
// (51 places, by its square); set to 60 alone, the game ran at twice its
// speed (the first build that tried). What the whole world does follow is
// the engine's one speed, the slow motion's (+0x3A4 of the object at
// -0x6718(r13)). TLS_SLOWMO60=1: the frames flip at every retrace (the graphics
// device's +0xCC cleared before its retrace callbacks read it) and every
// consumer of the speed is handed half of it (g_tls_speed, by
// tools/speed60.py in the recompiled code): half steps, twice as often.
// What does not follow the speed runs twice as fast: an experiment.
// TLS_FPSLOG=1 reports the frames presented per guest second.
constexpr uint32_t kSda = 0x808856C0;
uint32_t want_fps = [] { const char* e = std::getenv("TLS_SLOWMO60"); return e && *e == '1' ? 60u : 30u; }();
bool fpslog = std::getenv("TLS_FPSLOG") != nullptr;
uint64_t fps_t0 = 0;
uint32_t fps_n = 0;
void every_retrace() {
    if (want_fps != 60) return;
    if (uint32_t gd = ld32(kSda - 0x67E0)) st32(gd + 0xCC, 0);
}
void frame_rate() {
    if (!fpslog) return;
    uint64_t t = os_tb_now();
    if (!fps_t0) fps_t0 = t;
    fps_n++;
    if (t - fps_t0 >= 60750000ull * 5) {
        rt_log("tls: %.1f frames a second", fps_n / ((t - fps_t0) / 60750000.0));
        fps_t0 = t; fps_n = 0;
    }
}

// The wrist strap screen (StrapTask, its state at +0x48: 1 fading in, 0
// waiting for a button or 599 frames, 2 fading out over 15 frames, then the
// next sequence). Sent straight to the end of its fade out. TLS_STRAP=1
// keeps it.
bool strap = std::getenv("TLS_STRAP") != nullptr;
PPCFunc o_strap;

// At native 60, the parts of the game that count frames as a whole and do
// not follow the engine's speed step every other frame (30 a second):
// the interface's 2D animations, movies, the cinematics' timeline, the
// title sequence. TLS_NATIVE30=0 runs them every frame.
bool native_halves = [] { const char* e = std::getenv("TLS_NATIVE30"); return !(e && *e == '0'); }();

// Keep input thresholds and the aiming camera's response in seconds when
// the Android trial runs the game loop twice as often.
#ifdef TLS_STATIC_GAME
uint32_t ticks_per_step = 1;
#else
constexpr uint32_t ticks_per_step = 1;
#endif

PPCFunc o_mtx, o_texmtx, o_shape, o_d2a, o_movie_task, o_thp, o_thp_decode, o_event, o_title, o_player;
// TLS_OBJLOG=file: each player-object update, its frame, address and position (+0x600..+0x608)
FILE* objlog = [] { const char* e = std::getenv("TLS_OBJLOG"); return e ? std::fopen(e, "w") : nullptr; }();
void player_update(PPCContext& c) {
#ifdef TLS_STATIC_GAME
    if (tls_bench::active) {
        auto& sample = tls_bench::sample;
        uint32_t o = c.r[3];
        const uint32_t manager = ld32(kSda - 0x5e20);
        uint32_t primary = 0;
        if (!(manager & 3) && ((manager >= 0x80000000 && manager <= 0x817fffb4) ||
                (manager >= 0x90000000 && manager <= 0x93ffffb4)) && ld32(manager) == 0x80794920u)
            primary = ld32(manager + 0x48);
        // Prefer the controlled actor. If the manager has not selected one,
        // stick to the same task for displacement measurements.
        if ((!sample.player || o == (primary ? primary : tls_bench::route.first_actor)) && !(o & 3) &&
            ((o >= 0x80000000u && o <= 0x817ff9f4u) || (o >= 0x90000000u && o <= 0x93fff9f4u))) {
            sample.player = true;
            sample.actor = o;
            sample.x = std::bit_cast<float>(ld32(o + 0x528));
            sample.z = std::bit_cast<float>(ld32(o + 0x530));
        }
    }
#endif
    if (objlog) {
        uint32_t o = c.r[3];
        auto f = [&](uint32_t off) { uint32_t v = ld32(o + off); float x; std::memcpy(&x, &v, 4); return x; };
        std::fprintf(objlog, "%u %08X %.4f %.4f %.4f %.4f\n", g_update, o, f(0x600), f(0x604), f(0x608), f(0x400));
    }
    o_player(c);
}
// TLS_TASKLOG=1: the frames these updates run in, on stderr (start and end of each run of frames).
bool tasklog = std::getenv("TLS_TASKLOG") != nullptr;
template <PPCFunc* O> void every_other(PPCContext& c) {
    if (tasklog) {
        static uint32_t calls = 0;
        if (calls++ % 60 == 0) std::fprintf(stderr, "task %s: call %u at frame %u\n",
            O == &o_d2a ? "d2a" : O == &o_movie_task ? "movie" : O == &o_thp_decode ? "thp" : O == &o_event ? "event" : "title", calls, g_update);
    }
    if (want_fps == 60 && native_halves && (g_update & 1)) return;
#ifdef TLS_STATIC_GAME
    if constexpr (O == &o_thp_decode) tls_trace::activity_note(tls_trace::ThpDecode);
    if constexpr (O == &o_event) tls_trace::activity_note(tls_trace::EventUpdate);
    if constexpr (O == &o_title) {
        tls_trace::activity_note(tls_trace::TitleUpdate);
        if (tls_bench::active) {
            const auto state = ld32(c.r[3] + 0x2ac);
            tls_bench::sample.title_state = state;
            if (state == 4 || state == 6 || (state >= 9 && state <= 11))
                tls_bench::sample.menu = true;
        }
    }
#endif
    (*O)(c);
}
void strap_update(PPCContext& c) {
    uint32_t t = c.r[3], state = ld32(t + 0x48);
    if (!strap && state <= 1) { st32(t + 0x48, 2); st32(t + 0x4C, 14); }
    o_strap(c);
}

// TLS_COUNTERS=FIRST,N,EVERY[,FILE] (EVERY 0: once): from the FIRST frame on, for N frames, the
// words of MEM1 and MEM2 that change by the same step every frame (frame
// counters and timers, integer or float), written to FILE (counters.tsv):
// what the game counts in frames, for 60 frames a second.
extern "C" __attribute__((noinline)) void tls_counters_done(long first) { asm volatile("" ::"r"(first)); }
struct CounterScan {
    long first = -1, n = 0, frame = 0, every = 0, window = 0;
    std::string file = "counters.tsv";
    std::vector<uint32_t> prev, step;            // per word: last value, its step (0: none yet / not steady)
    std::vector<uint8_t> state;                  // 0 unseen, 1 one value, 2 steady int, 3 steady float, 4 not steady
    static constexpr uint32_t kRegions[2][2] = {{0x80000000u, 0x01800000u}, {0x90000000u, 0x04000000u}};
    void run() {
        frame++;
        if (first < 0 || frame < first || frame > first + n) return;
        if (frame == first) ++window;
        size_t words = (0x01800000u + 0x04000000u) / 4;
        if (prev.empty()) { prev.assign(words, 0); step.assign(words, 0); state.assign(words, 0); }
        size_t k = 0;
        for (auto& r : kRegions) {
            const uint32_t* m = reinterpret_cast<const uint32_t*>(host(r[0]));
            for (uint32_t i = 0; i < r[1] / 4; ++i, ++k) {
                uint32_t v = __builtin_bswap32(m[i]);
                uint8_t& st = state[k];
                if (st == 4) continue;
                if (st == 0) { prev[k] = v; st = 1; continue; }
                uint32_t di = v - prev[k];
                float fa, fb;
                std::memcpy(&fa, &prev[k], 4);
                std::memcpy(&fb, &v, 4);
                float df = fb - fa;
                uint32_t dfw;
                std::memcpy(&dfw, &df, 4);
                bool is_float = std::isfinite(fa) && std::isfinite(fb) && std::fabs(fb) > 1e-6f && std::fabs(fb) < 1e7f &&
                                ((v >> 23) & 0xFF) > 0x60 && ((v >> 23) & 0xFF) < 0x98;
                if (st == 1) {
                    if (di == 0) { st = 4; continue; }
                    if (di <= 8 || di >= 0xFFFFFFF8u) { st = 2; step[k] = di; }
                    else if (is_float && std::fabs(df) < 100.0f) { st = 3; step[k] = dfw; }
                    else st = 4;
                } else if (st == 2) {
                    if (di != step[k]) st = 4;
                } else if (st == 3) {
                    float s0;
                    std::memcpy(&s0, &step[k], 4);
                    if (!is_float || std::fabs(df - s0) > 1e-3f * std::max(1.0f, std::fabs(s0))) st = 4;
                }
                prev[k] = v;
            }
        }
        if (frame == first + n) {
            FILE* f = std::fopen(file.c_str(), window == 1 ? "w" : "a");
            size_t ki = 0, cnt = 0;
            for (auto& r : kRegions)
                for (uint32_t i = 0; i < r[1] / 4; ++i, ++ki) {
                    if (state[ki] != 2 && state[ki] != 3) continue;
                    if (state[ki] == 2) std::fprintf(f, "%ld\t%08X\tint\t%d\t%u\n", first, r[0] + i * 4, (int32_t)step[ki], prev[ki]);
                    else {
                        float s0, v0;
                        std::memcpy(&s0, &step[ki], 4);
                        std::memcpy(&v0, &prev[ki], 4);
                        std::fprintf(f, "%ld\t%08X\tfloat\t%g\t%g\n", first, r[0] + i * 4, s0, v0);
                    }
                    cnt++;
                }
            std::fclose(f);
            rt_log("tls: %zu steady counters over frames %ld to %ld written to %s", cnt, first, first + n, file.c_str());
            tls_counters_done(first);                     // a place for a debugger to stop
            prev.clear(); prev.shrink_to_fit(); step.clear(); step.shrink_to_fit(); state.clear(); state.shrink_to_fit();
            if (every > 0) first += every;                // the next window
        }
    }
    CounterScan() {
        if (const char* e = std::getenv("TLS_COUNTERS")) {
            char buf[256] = "";
            std::sscanf(e, "%ld,%ld,%ld,%255s", &first, &n, &every, buf);
            if (*buf) file = buf;
        }
    }
} counter_scan;

// Visual options from the Dolphin wiki's codes (docs/dolphin-codes.md, sergx12), written every
// frame as the Gecko codes are: TLS_SHADOWS_HQ=1 (no blocky simplified shadows),
// TLS_NO_GRADING=1 (no color-grading pass), TLS_DOF_SOFT=1 (depth of field radius 1.5 -> 0.375),
// TLS_GODRAYS_HALF=1 (light shafts 255 -> 127.5)
struct Poke { uint32_t addr, value; };
// Android passes preferences after the shared library is loaded. Read
// them at hook installation, before a game frame can use these settings.
std::vector<Poke> pokes;
std::vector<Poke> visual_settings() {
    std::vector<Poke> v;
    auto on = [](const char* n) { const char* e = std::getenv(n); return e && *e == '1'; };
    if (on("TLS_SHADOWS_HQ")) v.push_back({0x80C94C70, 0});
    if (on("TLS_NO_GRADING")) v.push_back({0x80C94B84, 0});
    if (on("TLS_DOF_SOFT"))
        for (uint32_t a : {0x80C9495Cu, 0x80C94960u, 0x80794DA0u, 0x80794DA4u}) v.push_back({a, 0x3EC00000});
    if (on("TLS_GODRAYS_HALF")) v.push_back({0x80880E2C, 0x42FF0000});
    return v;
}
// The 2D animations (data/d2anime/*.d2a) drawn at another size: which one a D2A_Task plays is noted as
// it is made; while it draws, its elements are placed anew about a point of the screen (D2ACommon_Placement).
struct D2aScale { const char* name; float scale, x, y; };
// (x, y: the middle of what is seen of it, on the game's 640 x 448 screen)
// TLS_COPYRIGHT=0 to 100: the title screen's copyright line, percent of its size (default 60)
std::vector<D2aScale> d2a_scales = [] {
    std::vector<D2aScale> v;
    const char* e = std::getenv("TLS_COPYRIGHT");
    const int size = e && *e ? std::clamp(std::atoi(e), 0, 100) : 60;
    if (size < 100) v.push_back({"title_logo_nm.", size / 100.0f, 325, 394});
    return v;
}();
std::unordered_map<uint32_t, std::string> d2a_paths;
uint32_t g_aim_frame = 0;                                // when the crossbow's mark (ui_seek.d2a) was last drawn
const bool crossbow_a = std::getenv("TLS_CROSSBOW_A") != nullptr;
bool aiming() { return g_aim_frame && g_update - g_aim_frame <= 2 * ticks_per_step; }
uint32_t g_menu_frame = 0;                               // when a part of the menus (camp_*.d2a) was last drawn
bool in_menu() { return g_menu_frame && g_update - g_menu_frame <= 2 * ticks_per_step; }
const D2aScale* d2a_now = nullptr;                      // the scale of the one being drawn
const char* d2a_drawn = nullptr;                        // and its name
const bool d2a_log = std::getenv("TLS_D2ALOG") != nullptr;   // (all of them, and where each element lands)
PPCFunc o_d2a_init, o_d2a_draw, o_d2a_place;
void d2a_init(PPCContext& c) {
    std::string path;
    for (uint32_t a = c.r[5], n = 0; a && n < 200; ++a, ++n) { char ch = (char)ld8(a); if (!ch) break; path += ch; }
    path = path.substr(path.rfind('/') + 1);
    if (d2a_log) rt_log("d2a: frame %u made %s", g_update, path.c_str());
    d2a_paths[c.r[3]] = path;
    o_d2a_init(c);
}
void icons_variant(uint32_t v) {                       // (an XF load to 0x1110: gx_set_tex_filter in rt.h)
    st8(0xCC008000, 0x10);
    st32(0xCC008000, 0x1110);
    st32(0xCC008000, v);
}
// Build 79: LB, RB, LT and RT in the prompts have their own shapes. A prompt's button is three kinds of pictures, queued
// one after the other: a ring (ui_circle_line), a disc (ui_circle_white) and the letters over them (ui_font_con, a cell of
// it, several times for their dark edge). Where the letters are a shoulder button's, the ring and the disc around them
// become that button's line and body, which the redrawn letters' sheet has in its empty cells. Colours, fades and
// movement stay the animation's own.
void prompt_shapes(uint32_t from, uint32_t to, uint32_t variant) {
    constexpr uint32_t kTwoTextures = 0x807779F0, kNode = 0xB4;
    auto ok = [](uint32_t x) { return !(x & 3) && ((x >= 0x80000000 && x < 0x81700000) || (x >= 0x90000000 && x < 0x93F00000)); };
    auto f = [](uint32_t at) { return std::bit_cast<float>(ld32(at)); };
    enum { Ring, Disc, Letters };
    struct Part { int kind; uint32_t verts, tex_at, tex; float x, y, w; };
    Part parts[48];
    int n = 0;
    for (uint32_t a = from; a + 0x18 <= to && n < 48;) {
        if (ld32(a) != kTwoTextures || !ok(ld32(a + 8)) || !ok(ld32(a + 0x10)) || !ok(ld32(ld32(a + 0x10) + 0x24))) { a += 4; continue; }
        const uint32_t q = ld32(a + 8), t = ld32(a + 0x10), name = ld32(t + 0x24) + 6;
        auto is = [&](const char* s) { for (uint32_t i = 0; ; ++i) { if (ld8(name + i) != (uint8_t)s[i]) return false; if (!s[i]) return true; } };
        const int kind = is("data/texture/ui_circle_line.texture") ? Ring : is("data/texture/ui_circle_white.texture") ? Disc : is("data/texture/ui_font_con.texture") ? Letters : -1;
        if (kind >= 0) {
            Part p{kind, q, a + 0x10, t, 0, 0, 0};
            for (int i = 0; i < 4; ++i) { p.x += f(q + 0x20 * i) / 4; p.y += f(q + 0x20 * i + 4) / 4; }
            p.w = std::hypot(f(q + 0x20) - f(q), f(q + 0x24) - f(q + 4));
            parts[n++] = p;
        }
        a += kNode;
    }
    for (int l = 0; l < n; ++l) {
        if (parts[l].kind != Letters) continue;
        float u = 0, v = 0;
        for (int i = 0; i < 4; ++i) { u += f(parts[l].verts + 0x20 * i + 0x10); v += f(parts[l].verts + 0x20 * i + 0x14); }
        IconShape s;
        if (!icons_shape((int)u, (int)v, s, variant)) continue;      // (the sum of four corners is the cell's middle, in cells)
        for (int k = 0; k < n; ++k) {
            Part& p = parts[k];
            if (p.kind >= Letters || std::hypot(p.x - parts[l].x, p.y - parts[l].y) > parts[l].w * 0.5f) continue;
            // the picture's own directions on the screen, from its corners: right and down
            float rx = 0, ry = 0, dx = 0, dy = 0;
            for (int i = 0; i < 4; ++i) {
                const uint32_t q = p.verts + 0x20 * i;
                const float a = f(q + 0x10) > 0.5f ? 0.25f : -0.25f, b = f(q + 0x14) > 0.5f ? 0.25f : -0.25f;
                rx += f(q) * a, ry += f(q + 4) * a, dx += f(q) * b, dy += f(q + 4) * b;
            }
            const float* at = p.kind == Ring ? s.line : s.body;
            for (int i = 0; i < 4; ++i) {
                const uint32_t q = p.verts + 0x20 * i;
                const float a = f(q + 0x10) > 0.5f ? 1.0f : -1.0f, b = f(q + 0x14) > 0.5f ? 1.0f : -1.0f;
                st32(q, std::bit_cast<uint32_t>(p.x + rx * a * s.wide + dx * (b * s.tall - s.high)));
                st32(q + 4, std::bit_cast<uint32_t>(p.y + ry * a * s.wide + dy * (b * s.tall - s.high)));
                for (uint32_t set : {0x10, 0x18}) {                 // (the white under it, then the shape)
                    st32(q + set, std::bit_cast<uint32_t>(at[(a > 0) == s.left ? 2 : 0]));
                    st32(q + set + 4, std::bit_cast<uint32_t>(at[b > 0 ? 3 : 1]));
                }
            }
            st32(p.tex_at, parts[l].tex);
            p.kind = Letters + 1;                                    // (done: the letters come more than once)
        }
    }
}
void d2a_draw(PPCContext& c) {
    auto it = d2a_paths.find(c.r[3]);
    if (it != d2a_paths.end()) {
        for (const D2aScale& k : d2a_scales) if (it->second.find(k.name) != std::string::npos) d2a_now = &k;
        d2a_drawn = it->second.c_str();
        if (it->second == "ui_seek.d2a") g_aim_frame = g_update;
        const bool camp = it->second.starts_with("camp_");
        if (camp) g_menu_frame = g_update;
#ifdef TLS_STATIC_GAME
        if (tls_bench::active) {
            if (it->second == "title_cursor.d2a" || it->second.starts_with("title_logo_")) tls_bench::sample.menu = true;
            if (it->second == "ui_c_black_mask.d2a") tls_bench::sample.mask = true;
        }
        if (tls_trace::activity_enabled.load(std::memory_order_relaxed)) {
            if (camp) tls_trace::activity_note(tls_trace::CampDraw);
            else if (it->second == "ui_c_black_mask.d2a") tls_trace::activity_note(tls_trace::BlackMaskDraw);
        }
#endif
    }
    // the action prompt while aiming says SHOOT: its A is R's then (crossbow_buttons). Set from here on
    // and not around this draw, which only queues its pictures.
    static bool shoot = false;
    if (const bool now = !crossbow_a && aiming(); now != shoot) { shoot = now; icons_variant(now ? kIconsAiming : 0); }
    if (static const bool force = std::getenv("TLS_ICONTEST") != nullptr; force && !shoot) { shoot = true; icons_variant(kIconsAiming); }
    const uint32_t mgr = ld32(c.r[13] - 0x6810), from = ld32(mgr + 0xC);
    o_d2a_draw(c);
    prompt_shapes(ld32(mgr + 4) + from, ld32(mgr + 4) + ld32(mgr + 0xC), shoot ? kIconsAiming : 0);
    d2a_now = nullptr;
    d2a_drawn = nullptr;
}
void d2a_place(PPCContext& c) {
    static int depth = 0;                              // (it calls itself for the element's parent)
    const uint32_t out = c.r[4];
    ++depth;
    o_d2a_place(c);
    if (--depth || (!d2a_now && !d2a_drawn)) return;
    auto f = [&](int i) { return std::bit_cast<float>(ld32(out + 4 * i)); };
    if (d2a_drawn) {
        // log.txt names an animation as it comes on screen, not seen for half a minute (one a player
        // speaks of, by the time it showed)
        static std::unordered_map<std::string, uint32_t> last;
        auto [it, fresh] = last.try_emplace(d2a_drawn, g_update);
        if (fresh || g_update - it->second > 900) rt_log("d2a: %s on screen, frame %u", d2a_drawn, g_update);
        it->second = g_update;
    }
    if (d2a_log && d2a_drawn) rt_log("d2a: frame %u %s at %.1f %.1f scale %.3f %.3f %.3f", g_update, d2a_drawn, f(0), f(1), f(2), f(3), f(4));
    if (!d2a_now) return;
    const float to[4] = {d2a_now->x + (f(0) - d2a_now->x) * d2a_now->scale, d2a_now->y + (f(1) - d2a_now->y) * d2a_now->scale,
                         f(2) * d2a_now->scale, f(3) * d2a_now->scale};
    for (int i = 0; i < 4; ++i) st32(out + 4 * i, std::bit_cast<uint32_t>(to[i]));
}
// TLS_BATTLESTART=0 to 100: the size, in percent, of the action prompt's label where it is a long one,
// BATTLE START or BATTLE RESUME, in any language (default 70; the game writes them as large as SAVE or OPEN)
const int battle_percent = [] { const char* e = std::getenv("TLS_BATTLESTART"); return e && *e ? std::clamp(std::atoi(e), 0, 100) : 70; }();
PPCFunc o_text;
bool text_is(uint32_t at, const char* s) {               // the game's text is UTF-16
    for (;; ++s, at += 2) {
        if (ld16(at) != (uint8_t)*s) return false;
        if (!*s) return true;
    }
}
void text_draw(PPCContext& c) {
    const uint32_t t = c.r[3], str = ld32(t + 0x10);
    if (static const bool log = std::getenv("TLS_TEXTLOG") != nullptr; log && str) {     // each text the first time it is drawn
        static std::set<std::string> seen;
        std::string a;
        for (uint32_t i = 0; i < 60; ++i) { const uint32_t ch = ld16(str + 2 * i); if (!ch) break; a += ch < 127 ? (char)ch : '?'; }
        if (seen.insert(a).second) rt_log("text: frame %u at %08X \"%s\"", g_update, str, a.c_str());
    }
    // (the label is centred by its caller, which sets where it starts: the width, in letter widths, about 0.78
    // a capital; BATTLE START is 9.33)
    static const char* const labels[] = {"BATTLE START", "BATTLE RESUME", "RESUME BATTLE",       // English, Japanese
                                         "KAMPF BEGINNEN", "KAMPF FORTSETZEN", "COMBATTRE", "REPRENDRE LE COMBAT",
                                         "COMENZAR COMBATE", "CONTINUAR COMBATE", "COMBATTI!", "RIPRENDI LA BATTAGLIA"};
    float width = 0;
    if (str && ld16(str) >= 'B' && ld16(str) <= 'R')
        for (const char* l : labels)
            if (text_is(str, l)) { width = std::strlen(l) * 0.7775f; break; }
    if (!width || battle_percent == 100) { o_text(c); return; }
    const float k = battle_percent / 100.0f;
    const uint32_t at[] = {0x14, 0x18, 0x1C, 0x20, 0x64, 0x68};   // x, y (its top), letter width and height, the shadow
    uint32_t keep[6];
    float v[6];
    for (int i = 0; i < 6; ++i) v[i] = std::bit_cast<float>(keep[i] = ld32(t + at[i]));
    v[0] += v[2] * width * (1 - k) / 2;
    v[1] += v[3] * (1 - k);                              // it stays as near the button
    for (int i = 2; i < 6; ++i) v[i] *= k;
    for (int i = 0; i < 6; ++i) st32(t + at[i], std::bit_cast<uint32_t>(v[i]));
    o_text(c);
    for (int i = 0; i < 6; ++i) st32(t + at[i], keep[i]);
}
// The movie player (THPPlayer, 807C9AA0): +0x50 the movie's frames, +0x80 its size, +0x14C the decoded
// frame's three planes, +0x158 which frame it is.
const char* const icons_env = std::getenv("TLS_ICONS");
void movie_decode(PPCContext& c) {
    every_other<&o_thp_decode>(c);
    if (!icons_env) return;
    constexpr uint32_t at = 0x807C9AA0;
    static uint32_t last = ~0u;
    const uint32_t frame = ld32(at + 0x158), w = ld32(at + 0x80), h = ld32(at + 0x84);
    if (w != 512 || h != 224 || frame == last) return;
    last = frame;
    uint8_t* plane[3];
    for (int i = 0; i < 3; ++i) {
        const uint32_t a = ld32(at + 0x14C + 4 * i);
        if (a < 0x80000000u) return;
        plane[i] = g_mem + a;
    }
    padfilm_draw((int)ld32(at + 0x50), (int)frame, (int)w, (int)h, plane[0], plane[1], plane[2],
                 *icons_env == 'b' || *icons_env == 'q', *icons_env == 'p' || *icons_env == 'q');
}
// The game's texts, by number: put right in place the first time one is asked for (icons_text).
PPCFunc o_message;
void message_find(PPCContext& c) {
    const uint32_t n = ld32(c.r[3]), table = ld32(c.r[3] + 4), id = c.r[5];
    for (uint32_t i = 0; i < n; ++i) {
        if (ld32(table + 8 * i) != id) continue;
        const uint32_t at = ld32(table + 8 * i + 4);
        std::u16string t;
        for (char16_t ch; at && t.size() < 4096 && (ch = (char16_t)ld16(at + 2 * (uint32_t)t.size())); ) t += ch;
        if (icons_text(id, t))
            for (size_t k = 0; k <= t.size(); ++k) st16(at + 2 * (uint32_t)k, k < t.size() ? t[k] : 0);
        break;
    }
    o_message(c);
}
// TLS_HINTS=once: a spoken line that a battle's script says over and over (Dagran's "The archers on the
// bridge are calling reinforcements", every 7 seconds until they are down) is heard once per battle.
// A repeat still runs, for as long as its voice would take, with no voice and an empty subtitle: the
// scripts wait for the line's end and set flags at it. TLS_SAYLOG=1 lists the lines as they start.
// The subtitle's task: +0x4C the line, +0x50 its state (0: idle, 1: waiting for the voice, 2: showing),
// +0x60 its priority, +0x7C a line of its own, which it lends the second window as an empty one.
// A line (0x38 bytes): its number, +8 the text, +0xC the speaker, +0x10 the voice, +0x34 the time.
const bool hints_once = [] { const char* e = std::getenv("TLS_HINTS"); return e && !std::strcmp(e, "once"); }();
const bool say_log = std::getenv("TLS_SAYLOG") != nullptr;
const uint32_t kGame = kSda - 0x6290;               // the game's manager (its address): +0x5638 is 0 during a battle
const uint32_t kNoText = kSda - 0x6258;
const uint32_t kLineSize = 0x38;
PPCFunc o_say, o_say_next, o_lines_load;
struct {
    std::set<std::string> lines;                    // by voice: said in this battle
    std::string last;
    std::array<uint32_t, kLineSize / 4> own{};      // the task's own line, as the game left it
    uint32_t borrowed = 0;                          // the task whose own line holds a silent repeat
    void forget() { lines.clear(); last.clear(); }
} said;
bool in_battle() { const uint32_t game = ld32(kGame); return game && ld32(game + 0x5638) == 0; }
std::string line_voice(uint32_t line) {
    std::string v;
    for (uint32_t i = 0; i < 0x20; ++i) { const char ch = (char)ld8(line + 0x10 + i); if (!ch) break; v += ch; }
    return v;
}
void say(PPCContext& c, PPCFunc original) {
    const uint32_t task = c.r[3], line = c.r[4], from = c.lr, state = ld32(task + 0x50), own = task + 0x7C;
    // busy with something more important: the game drops the line
    if (!line || (state && c.f[1] < std::bit_cast<float>(ld32(task + 0x60)))) return original(c);
    const std::string voice = line_voice(line);
    // the script's lines and those queued behind them; not the battle cries, which the characters' own code starts
    const bool scripted = from == 0x803A58C0u || from == 0x803A58B0u || from == 0x803B6868u;
    const bool counts = hints_once && scripted && !voice.empty() && in_battle();
    const bool silent = counts && said.lines.count(voice);
    if (say_log) rt_log("say: frame %u, no. %u %s from %08X%s%s", g_update, ld32(line), voice.c_str(), from, in_battle() ? ", in battle" : "", silent ? ", a repeat: silent" : "");
    // cut short before it was over: it may be said again
    if ((state == 1 || state == 2) && !said.last.empty() && said.last != voice) said.lines.erase(said.last);
    said.last.clear();
    if (said.borrowed == task) {
        for (uint32_t i = 0; i < said.own.size(); ++i) st32(own + 4 * i, said.own[i]);
        said.borrowed = 0;
    }
    if (counts && !silent) { said.lines.insert(voice); said.last = voice; }
    if (!silent) return original(c);
    int32_t time = (int32_t)ld32(line + 0x34);
    if (time <= 0) time = (int32_t)c.r[5];
    if (time <= 0) {                                // as the game does: by the voice's length
        PPCContext keep = c;
        c.r[3] = line + 0x10;
        ppc_call_indirect(c, 0x8021F3E8u);
        time = (int32_t)c.r[3];
        c = keep;
        if (time <= 0) time = 0x96;
    }
    for (uint32_t i = 0; i < said.own.size(); ++i) { said.own[i] = ld32(own + 4 * i); st32(own + 4 * i, ld32(line + 4 * i)); }
    said.borrowed = task;
    st32(own + 8, kNoText);
    st32(own + 0xC, 0);
    st32(own + 0x10, 0);
    st32(own + 0x34, (uint32_t)time);
    c.r[4] = own;
    original(c);
}
// TLS_BLOOM=0 to 100: the bloom's strength in percent (0: the pass left out). The game's own settings,
// set per area, are put back after each use, so the areas keep their differences.
const uint32_t kFxSettings = kSda - 0x6718;         // the settings block (its address): +0x54 bloom on, +0x68 its strength
int bloom_percent = 100;
PPCFunc o_fx_queue, o_bloom;
void with_setting(PPCContext& c, PPCFunc f, uint32_t at, uint32_t value) {
    const uint32_t keep = ld32(at);
    st32(at, value);
    f(c);
    st32(at, keep);
}
void fx_queue(PPCContext& c) { with_setting(c, o_fx_queue, ld32(kFxSettings) + 0x54, 0); }
void bloom_draw(PPCContext& c) {
    const uint32_t at = ld32(kFxSettings) + 0x68;
    static uint32_t said = 0;
    if (ld32(at) != said) {
        said = ld32(at);
        rt_log("bloom: this area adds it %u times at %.2f; shown at %d percent", ld32(at - 4), std::bit_cast<float>(said), bloom_percent);
    }
    with_setting(c, o_bloom, at, std::bit_cast<uint32_t>(std::bit_cast<float>(ld32(at)) * (float)bloom_percent / 100.0f));
}
void burst_frame();
void swap_wait(PPCContext& c);
void swap_frame(PPCContext& c) {
    const uint32_t from = c.lr;
    swap_wait(c);
    state_frame(c, from);                              // a save state: taken, or put back, here (state.cpp)
}
void swap_wait(PPCContext& c) {
    ++g_update;
#ifdef TLS_PORTABLE
    ++tls_model::frame;
#endif
#ifdef TLS_STATIC_GAME
    // Sample once at the same game-thread boundary as the benchmark.
    // No input injection or changes to guest state in normal play.
    const bool tracing = tls_trace::activity_enabled.load(std::memory_order_relaxed) ||
                         tls_trace::cadence_sampling.load(std::memory_order_relaxed);
    if (tls_bench::active || tracing) {
        const auto field = tls_bench::read_field();
        const auto ev = tls_bench::read_event(ld32(kSda - 0x6180));
        if (tracing)
            tls_trace::guest_sample(ev.id, ev.active, ev.accelerated, ev.eligible, field.normal, field.cutscene);
        if (tls_bench::active) {
            auto& s = tls_bench::sample;
            s.event_id = ev.id;
            s.event = ev.active;
            s.eligible = ev.eligible;
            s.accelerated = ev.accelerated;
            s.normal = field.normal;
            s.cinematic = field.cutscene;
            s.can_press = field.can_press;
            tls_bench::tick(tls_trace::stamp(tls_trace::Clock::now()));
        }
    }
#endif
    if (hints_once && !in_battle()) said.forget();
    burst_frame();
    for (const Poke& k : pokes) st32(k.addr, k.value);
    if (survey_file && g_update % 600 == 0) survey_write();
    frame_rate();
    counter_scan.run();
    if (hitch_on) {
        int64_t now = now_us(), last = swap_at.exchange(now);
        uint32_t n = swaps.fetch_add(1) + 1;
        if (last && now - last > 60000) rt_log("hitch: frame %u took %.1f ms", n, (now - last) / 1000.0);
    }
    ring("swap", c);
    o_swap(c);
    ring("swap>", c);
    if (ahead) return;
    ppc_call_indirect(c, kOSDisableInterrupts);
    uint32_t level = c.r[3];
    while (ring_count() > 0) {                         // asleep with interrupts off, as the SDK means it
        c.r[3] = kRingQueue;
        ppc_call_indirect(c, kOSSleepThread);
    }
    c.r[3] = level;
    ppc_call_indirect(c, kOSRestoreInterrupts);
}

// The engine's own wait (at most one frame queued) enables interrupts and
// then sleeps: here a pending interrupt is taken right there, and a frame
// that leaves the ring then wakes no one. With nothing left to leave, the
// game slept for good (seen once under load, after its third frame, and at
// once with the wait above). The ring's queue is woken at every retrace too:
// a lost wake-up costs a retrace at most.
void post_retrace(PPCContext& c) {
    every_retrace();
    ring("post", c);
    o_post(c);
    c.r[3] = kRingQueue;
    ppc_call_indirect(c, kOSWakeupThread);
}

// The equipment's textures (the bodies') are made at load time: the GP
// composes them (atn::TextureComposite), GXCopyTex puts them in RAM as
// RGBA8, and the CPU turns that copy's tiles into rows in place
// (atnTex_Unswizzle), merges an alpha mask and compresses it to CMPR
// (atnTex_CompressCopy). wiikit keeps EFB copies on the host GPU: the copy's
// bytes are written into RAM before the game first reads them, or the
// bodies come out black. (The mask is a texture from the disc: no copy.)
PPCFunc o_unswizzle, o_composite;
int64_t g_t_copy = 0, g_t_unswz = 0, g_t_dd = 0, g_t_cmpr = 0;
PPCFunc o_drawdone, o_cmpr;                  // TLS_HITCH: the parts of a composite's time
int64_t now_us();
// Aiming (ZL, then ZR to look closer) moves the camera in a few equal steps, 65 to 45 degrees in five
// frames, 45 to 27 in four, starting and stopping at full speed, and leaves in two. Build 48: those
// steps are taken up by an offset that dies away smoothly (a critically damped spring), so the view
// eases in and out; the player's own turning meanwhile is not held back, and the game's camera itself
// is not touched: only what it hands to the graphics (atnGfx_SetCamera: eye +8, target +0x14, angle of
// view +0x50). TLS_AIM_RAW=1: as the game has it.
// The triggers do what the bumpers do (build 76). RT (ZR) presses R as well. LT (ZL) has jobs of its own:
// in the field it aims, and there it is left alone; in the menus a short press is L (the character
// before), and held it is ZL (turning the figure on the Equip screen). TLS_TRIGGERS=own: as the game has it.
void trigger_buttons(int chan, ClassicState& s) {
    constexpr uint32_t ZR = 0x0004, ZL = 0x0080, R = 0x0200, L = 0x2000, kHeld = 7, kTap = 3;   // (game frames of 1/30 s)
    struct Lt { bool down = false, menu = false; uint32_t since = 0, tap = 0; };
    static Lt lts[4];
    if (chan < 0 || chan > 3) return;
    if (s.buttons & ZR) s.buttons |= R;
    Lt& t = lts[chan];
    const bool down = s.buttons & ZL;
    if (down && !t.down) { t.menu = in_menu(); t.since = g_update; }
    if (t.menu) {
        const bool held = g_update - t.since >= kHeld * ticks_per_step;
        if (down && !held) s.buttons &= ~ZL;
        if (!down && t.down && !held) t.tap = g_update + kTap * ticks_per_step;
    }
    t.down = down;
    if (t.tap) { if (g_update < t.tap) s.buttons |= L; else t.tap = 0; }
}
// The crossbow's buttons (build 56): the game shoots with A and looks closer with R or ZR; here R and ZR
// shoot and A looks closer, while the aiming mark (ui_seek.d2a) is on the screen. A button keeps the job
// it was pressed for until it is let go. TLS_CROSSBOW_A=1: as the game has it.
void crossbow_buttons(int chan, ClassicState& s) {
    static const uint32_t bit[3] = {0x0010, 0x0004, 0x0200}, job[3] = {0x0004, 0x0010, 0x0010};   // A, ZR, R
    static uint32_t was[4] = {};
    static bool other[4][3] = {};
    if (chan < 0 || chan > 3) return;
    uint32_t out = s.buttons & ~0x0214u;
    for (int i = 0; i < 3; ++i) {
        if (!(s.buttons & bit[i])) continue;
        if (!(was[chan] & bit[i])) other[chan][i] = aiming();
        out |= other[chan][i] ? job[i] : bit[i];
    }
    was[chan] = s.buttons;
    s.buttons = out;
}
PPCFunc o_setcam;
const bool aim_raw = std::getenv("TLS_AIM_RAW") != nullptr;
void set_camera(PPCContext& c) {
    static const uint32_t at[7] = {0x8, 0xC, 0x10, 0x14, 0x18, 0x1C, 0x50};
    static float was[7], off[7], vel[7];
    static uint32_t last_frame = 0, held_was = 0;
    static int window = 0;
    static bool have = false, active = false;
    if (aim_raw) return o_setcam(c);
    const uint32_t gfx = c.r[3], cam = c.r[4], lr = c.lr;
    float now[7];
    for (int i = 0; i < 7; ++i) { uint32_t v = ld32(cam + at[i]); std::memcpy(&now[i], &v, 4); }
    if (g_update != last_frame) {                                 // (once a frame)
        const uint32_t held = video_classic(0).buttons & (aiming() ? 0x0294 : 0x0084);   // ZL, ZR; R and A while aiming
        if (held != held_was) window = 45 * ticks_per_step;
        else if (window) --window;
        held_was = held;
        const float zoom = std::fabs(now[6] - was[6]);
        float move = 0;
        for (int i = 0; i < 3; ++i) move += (now[i] - was[i]) * (now[i] - was[i]);
        if (!have || g_update != last_frame + 1 || zoom > 0.4f || move > 100 * 100) {   // a cut
            active = false;
            for (int i = 0; i < 7; ++i) off[i] = vel[i] = 0;
        } else if (window && zoom > 0.01f) {
            active = true;
            for (int i = 0; i < 7; ++i) off[i] += was[i] - now[i];
        }
        if (active) {
            const float w = 0.6f / ticks_per_step, e = std::exp(-w);
            for (int i = 0; i < 7; ++i) {
                const float t = vel[i] + w * off[i];
                off[i] = (off[i] + t) * e;
                vel[i] = (vel[i] - w * t) * e;
            }
            if (std::fabs(off[6]) + std::fabs(vel[6]) < 5e-4f && std::fabs(off[0]) + std::fabs(off[1]) + std::fabs(off[2]) < 0.02f) {
                active = false;
                for (int i = 0; i < 7; ++i) off[i] = vel[i] = 0;
            }
        }
        std::memcpy(was, now, sizeof was);
        have = true;
        last_frame = g_update;
    }
    if (!active) return o_setcam(c);
    auto put = [&](const float* o) {                              // the fields, then what the game works out from them
        for (int i = 0; i < 7; ++i) { float f = now[i] + (o ? o[i] : 0.0f); uint32_t v; std::memcpy(&v, &f, 4); st32(cam + at[i], v); }
        c.r[3] = cam;
        ppc_call_indirect(c, 0x8004B378u);                        // atnCamera_Calc
    };
    put(off);
    c.r[3] = gfx; c.r[4] = cam; c.lr = lr;
    o_setcam(c);
    put(nullptr);
    c.lr = lr;
}

// A burst of composites (a menu opening, a saved game loading), one log line once it is over.
struct Burst {
    int64_t last = 0, all = 0, dd = 0, copy = 0, unswz = 0, cmpr = 0, worst = 0;
    int n = 0;
    void add(int64_t t) {
        ++n; all += t; dd += g_t_dd; copy += g_t_copy; unswz += g_t_unswz; cmpr += g_t_cmpr;
        worst = std::max(worst, t);
        last = now_us();
    }
    void frame() {                                                // each frame's end
        if (!n || now_us() - last < 1000000) return;
        rt_log("perf: %d equipment textures composed in %.0f ms, the slowest %.0f (waiting for the renderer %.0f, copied back from the GPU %.0f, "
               "tiles to rows %.0f, compressed %.0f, the rest %.0f)", n, all / 1000.0, worst / 1000.0, dd / 1000.0, copy / 1000.0, unswz / 1000.0,
               cmpr / 1000.0, (all - dd - copy - unswz - cmpr) / 1000.0);
        *this = {};
    }
} g_burst;
void burst_frame() { g_burst.frame(); }
void unswizzle(PPCContext& c) {                       // (data, format, w, h)
    int64_t t0 = now_us();
    gx_copy_to_ram(c.r[3] & 0x3FFFFFFF);
    int64_t t1 = now_us();
    o_unswizzle(c);
    g_t_copy += t1 - t0;
    g_t_unswz += now_us() - t1;
}

// atnTex_CompressCopy done natively (build 47): the same bytes, without running the Wii's own
// encoder as translated code, block by block (about 16,000 blocks a texture; loading a saved game
// composes some 30 textures one after the other). src holds A R G B rows; the encoder takes each
// 4x4 block's darkest and brightest corner as the two colours, and the blocks go to dst in the
// GX's order (2x2 in each 8x8 tile), their bytes turned for it.
// TLS_DXTCHECK=1: the game's own encoder runs too and the two results are compared.
void dxt_block(const uint8_t* src, uint32_t stride, uint8_t* o) {
    int px[16][3];
    bool clear[16], three = false;
    for (int i = 0; i < 16; ++i) {
        const uint8_t* q = src + (i >> 2) * stride + (i & 3) * 4;
        px[i][0] = q[1]; px[i][1] = q[2]; px[i][2] = q[3];
        clear[i] = q[0] < 0x7F;
        if (i && clear[i]) three = true;                          // (the first pixel is not looked at, as in the original)
    }
    int lo[3], hi[3];
    for (int k = 0; k < 3; ++k) {
        lo[k] = hi[k] = px[0][k];
        for (int i = 1; i < 16; ++i) { lo[k] = std::min(lo[k], px[i][k]); hi[k] = std::max(hi[k], px[i][k]); }
    }
    auto c565 = [](const int* c) { return (uint32_t)((c[0] << 8 & 0xF800) | (c[1] << 3 & 0x7E0) | c[2] >> 3); };
    const uint32_t cl = c565(lo), ch = c565(hi);                  // (each channel's lowest and highest: cl <= ch)
    if (cl == ch) three = true;
    int pal[4][3];
    const int n = three ? 3 : 4;
    for (int k = 0; k < 3; ++k) {
        if (three) { pal[0][k] = lo[k]; pal[1][k] = hi[k]; pal[2][k] = (lo[k] >> 1) + (hi[k] >> 1); }
        else { pal[0][k] = hi[k]; pal[1][k] = lo[k]; pal[2][k] = (5 * hi[k] + 3 * lo[k]) >> 3; pal[3][k] = (5 * lo[k] + 3 * hi[k]) >> 3; }
    }
    const uint32_t c0 = three ? cl : ch, c1 = three ? ch : cl;
    o[0] = (uint8_t)(c0 >> 8); o[1] = (uint8_t)c0; o[2] = (uint8_t)(c1 >> 8); o[3] = (uint8_t)c1;
    for (int r = 0; r < 4; ++r) {
        uint32_t bits = 0;
        for (int x = 0; x < 4; ++x) {
            const int i = r * 4 + x;
            uint32_t at = 3;
            if (!three || !clear[i]) {
                int best = INT_MAX;
                for (int j = 0; j < n; ++j) {
                    const int a = px[i][0] - pal[j][0], b = px[i][1] - pal[j][1], c = px[i][2] - pal[j][2], d = a * a + b * b + c * c;
                    if (d < best) { best = d; at = (uint32_t)j; }
                }
            }
            bits = bits << 2 | at;
        }
        o[4 + r] = (uint8_t)bits;
    }
}

void compress_copy(PPCContext& c) {                   // (src, dst, w, h)
    const uint32_t src = c.r[3], dst = c.r[4], w = c.r[5] & 0xFFFF, h = c.r[6] & 0xFFFF;
    int64_t t0 = now_us();
    // (whole 8x8 tiles only: the original's order for anything else is its own)
    if (!w || !h || (w | h) & 7) { o_cmpr(c); g_t_cmpr += now_us() - t0; return; }
    static const bool check = std::getenv("TLS_DXTCHECK") != nullptr;
    const uint32_t bw = w / 4, bh = h / 4, size = w * h / 2;
    static std::vector<uint8_t> out;
    out.resize(size);
    const uint8_t* s = static_cast<const uint8_t*>(host(src));
    for (uint32_t y = 0; y < bh; ++y)
        for (uint32_t x = 0; x < bw; ++x) {
            const uint32_t tile = (y / 2) * (bw / 2) + x / 2;
            dxt_block(s + (size_t)y * 4 * w * 4 + x * 16, w * 4, &out[(tile * 4 + (y & 1) * 2 + (x & 1)) * 8]);
        }
    if (check) {
        o_cmpr(c);
        uint32_t bad = 0;
        const uint8_t* d = static_cast<const uint8_t*>(host(dst));
        for (uint32_t i = 0; i < size; ++i) bad += d[i] != out[i];
        rt_log("dxtcheck: %ux%u, %u of %u bytes differ", w, h, bad, size);
    } else {
        std::memcpy(host(dst), out.data(), size);
        c.r[3] = dst; c.r[4] = size;
        c.lr = 0x800D7190u;
        ppc_call_indirect(c, 0x805ED190u);                        // DCFlushRange, as the original ends
    }
    g_t_cmpr += now_us() - t0;
}

// The game's language: an index into its suffixes "_jp _en _de _fr _es _it" (80731460), at -0x6800(r13).
// main sets it from the console's (SCGetLanguage, 8047A534), but the American program turns Japanese into
// English there; the text of all six is on the disc. TLS_LANGUAGE=ja|en|de|fr|es|it chooses it (SETUP's
// Game language, which also gives wiiboot --language for the HOME menu and the console's own messages).
constexpr uint32_t kLanguage = 0x8087EEC0;
const int language_env = [] {
    static const char* codes[] = {"ja", "en", "de", "fr", "es", "it"};
    if (const char* e = std::getenv("TLS_LANGUAGE"))
        for (int i = 0; i < 6; ++i) if (!std::strcmp(e, codes[i])) return i;
    return -1;
}();
int language() { const uint32_t l = ld32(kLanguage); return l < 6 ? (int)l : 1; }
PPCFunc o_language;
void language_set(PPCContext& c) {
    if (language_env >= 0) c.r[3] = (uint32_t)language_env;
    o_language(c);
    rt_log("tls: game language %d", language());
}

// The HOME menu, made for a PC: its "Wii Menu" button (which wiikit takes
// as leaving) reads "Exit Game", and its question "Return to your desktop?", in each language. The
// menu's font only has the glyphs its own messages use (no E, C or Q,
// for one), hence the wording (and the Japanese question is left as it is: its font lacks the kana).
// The menu's files are loaded by HBMRsoCreate (HBMDataInfo: +0 the layout
// archive, U8, one for each language; +8 the messages, UTF-16 CSV, all languages in one), and the menu keeps
// pointing into them: both are rewritten in place once it returns, the text at the same length.
const uint8_t kExitLabel[6][240 * 64 / 2] = {
#include "hbm-exit-label.inc"
};
PPCFunc o_hbm_create;

// A file's bytes in a U8 archive at guest address a, by its name.
uint32_t u8_file(uint32_t a, const char* name, uint32_t& size) {
    if (!a || ld32(a) != 0x55AA382Du) return 0;
    uint32_t root = a + ld32(a + 4), n = ld32(root + 8), names = root + n * 12;
    if (n > 0x10000) return 0;
    for (uint32_t i = 1; i < n; ++i) {
        uint32_t node = root + i * 12, tn = ld32(node);
        if (tn >> 24) continue;                                   // a directory
        uint32_t k = 0, at = names + (tn & 0xFFFFFF);
        while (name[k] && ld8(at + k) == (uint8_t)name[k]) ++k;
        if (name[k] || ld8(at + k)) continue;
        size = ld32(node + 8);
        return a + ld32(node + 4);
    }
    return 0;
}

void hbm_label(uint32_t arc) {
    uint32_t size = 0, tpl = u8_file(arc, "tx_btn_L_00.tpl", size);
    if (!tpl || ld32(tpl) != 0x0020AF30u || !ld32(tpl + 4)) return;
    // TPLBind may have made its offsets pointers already.
    auto at = [tpl](uint32_t v) { return v >= 0x80000000u ? v : tpl + v; };
    uint32_t img = at(ld32(at(ld32(tpl + 8))));                   // the first image's header
    uint32_t data = at(ld32(img + 8));
    const uint8_t* label = kExitLabel[language()];
    if (ld16(img) != 64 || ld16(img + 2) != 240 || ld32(img + 4) != 0 || data + sizeof kExitLabel[0] > tpl + size) return;
    std::memcpy(host(data), label, sizeof kExitLabel[0]);
    rt_log("tls: HOME menu: \"Wii Menu\" now reads \"Exit Game\" (language %d)", language());
}

void hbm_text(uint32_t csv, uint32_t span) {
    // (each the same length as what it replaces: the shorter ones are made up with spaces, half before)
    static const std::pair<std::u16string_view, std::u16string_view> swaps[] = {
        {u"Return to the Wii Menu?", u"Return to your desktop?"},
        {u"Zur\u00FCck zum Wii-Men\u00FC?", u"Zur\u00FCck zum Desktop?"},
        {u"Voulez-vous retourner au menu Wii?", u"Voulez-vous retourner au bureau?"},
        {u"\u00BFDeseas volver al men\u00FA de Wii?", u"\u00BFDeseas volver al escritorio?"},
        {u"Vuoi tornare al menu Wii?", u"Vuoi tornare al desktop?"},
    };
    int done = 0;
    for (const auto& [from, to] : swaps) {
        std::u16string put(from.size(), u' ');
        put.replace((from.size() - to.size()) / 2, to.size(), to);
        const uint32_t n = (uint32_t)from.size();
        for (uint32_t at = csv; at + n * 2 <= csv + span; at += 2) {
            uint32_t k = 0;
            while (k < n && ld16(at + k * 2) == from[k]) ++k;
            if (k < n) continue;
            for (k = 0; k < n; ++k) st16(at + k * 2, put[k]);
            ++done;
        }
    }
    if (done) rt_log("tls: HOME menu: its question now asks about the desktop (%d)", done);
}

void hbm_create(PPCContext& c) {
    uint32_t info = c.r[3];
    o_hbm_create(c);
    hbm_label(ld32(info));
    uint32_t csv = ld32(info + 8);
    if (csv && ld16(csv) == 0xFEFF) hbm_text(csv, 0x2000);       // home.csv: 4.5 KB
}

// The HOME menu's Reset (OSRestart): the game started again, where wiikit
// would only leave.
[[noreturn]] void restart(PPCContext&) {
    std::fflush(stdout);
    rt_log("tls: the game restarts");
    std::fflush(stderr);
#ifdef _WIN32
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (CreateProcessW(exe, GetCommandLineW(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
#else
    std::ifstream f("/proc/self/cmdline", std::ios::binary);
    std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<char*> argv;
    for (size_t i = 0; i < all.size(); i += std::strlen(&all[i]) + 1) argv.push_back(&all[i]);
    argv.push_back(nullptr);
    if (argv.size() > 1) execv("/proc/self/exe", argv.data());
#endif
    std::_Exit(0);
}

// The loading notice (a leaf and "Loading", data/d2anime/ui_loading.d2a)
// at screen transitions: never started, unless TLS_LOADING=1. Loads are
// short on a PC.
bool loading_notice = std::getenv("TLS_LOADING") && *std::getenv("TLS_LOADING") == '1';
PPCFunc o_loading;
void loading_show(PPCContext& c) {
#ifdef TLS_STATIC_GAME
    tls_trace::activity_note(tls_trace::LoadingRequest);
#endif
    if (loading_notice) o_loading(c);
}

// The game's blocking disc reads (8059DC50, 8059DD4C) start the read, and only then clear the flag its
// callback sets. A Wii's disc never answers that soon; a PC's can, and the cleared flag then left the game
// waiting for good: a black screen after three frames. The callback's answer is kept, and given again to a
// wait that finds the flag cleared. TLS_DISC_FAST=1 brings it about each time: these reads are done before
// DVDReadAsync returns (TLS_DISC_FAST=2: without the repair).
PPCFunc o_dvd_read, o_disc_turn, o_disc_done;
std::atomic<bool> g_disc_done{false};
std::atomic<uint32_t> g_disc_got{0};
int disc_fast = std::getenv("TLS_DISC_FAST") ? std::atoi(std::getenv("TLS_DISC_FAST")) : 0;
constexpr uint32_t DISC_DONE_CB = 0x80046398, DISC_FLAG = 0x6840, DISC_GOT = 0x683C;
void dvd_read(PPCContext& c) {
    const bool blocking = c.r[7] == DISC_DONE_CB;
#ifdef TLS_STATIC_GAME
    if (blocking) tls_trace::activity_note(tls_trace::BlockingRead);
#endif
    if (blocking) g_disc_done = false;
    o_dvd_read(c);
    if (blocking && disc_fast)
        for (int64_t t = now_us(); !g_disc_done && now_us() - t < 2000000;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            PPC_POLL(c);
        }
}
void disc_done(PPCContext& c) {
    g_disc_got = c.r[3];
    o_disc_done(c);
    g_disc_done = true;
}
void disc_turn(PPCContext& c) {
    if (g_disc_done && !ld32(c.r[13] - DISC_FLAG) && disc_fast != 2) {
        static int told = 0;
        if (told++ < 3) rt_log("tls: a disc read was done before the game waited for it: its answer given again");
        st32(c.r[13] - DISC_GOT, g_disc_got);
        st32(c.r[13] - DISC_FLAG, 1);
        return;
    }
    o_disc_turn(c);
}

// Save states: what this layer remembers of the game's objects, next to what the runtime keeps.
void port_state(State& s) {
    std::vector<uint32_t> at;
    for (auto& [a, path] : d2a_paths) at.push_back(a);
    s.list(at);
    if (!s.saving) d2a_paths.clear();
    for (uint32_t a : at) s.text(d2a_paths[a]);
    bool done = g_disc_done;
    uint32_t got = g_disc_got;
    s.io(done);
    s.io(got);
    g_disc_done = done;
    g_disc_got = got;
    std::vector<std::string> lines(said.lines.begin(), said.lines.end());
    uint32_t n = (uint32_t)lines.size();
    s.io(n);
    if (!s.saving) lines.resize(std::min(n, 4096u));
    for (std::string& l : lines) s.text(l);
    if (!s.saving) said.lines = {lines.begin(), lines.end()};
    s.text(said.last);
    s.io(said.own);
    s.io(said.borrowed);
}

constexpr const char* VERSION = "1.2";             // (setup/main.cpp has it too)
void install() {
    rt_log("tls: version %s", VERSION);
    if (const char* e = std::getenv("TLS_STATES"); e && *e) state_set_folder(e);
    state_set_port(1, port_state);
    state_set_painter(notice_paint);
    // Home and Esc: the exit menu, steered with the pad (the Wii's HOME menu needs its pointer)
    video_set_menu_painter([](int choice, int ww, int wh, MenuPicture& out) { exitmenu_paint(choice, ww, wh, out, language(), icons_env); });
    o_dvd_read = ppc_hook("DVDReadAsync", dvd_read);
    o_disc_turn = ppc_hook("DiscWait_Turn", disc_turn);
    o_disc_done = ppc_hook("DiscRead_Done", disc_done);
    o_unswizzle = ppc_hook("atnTex_Unswizzle", unswizzle);
    o_swap = ppc_hook("atnGfx_SwapFrame", swap_frame);
    o_strap = ppc_hook("StrapTask_Update", strap_update);
    pokes = visual_settings();
    const char* bloom = std::getenv("TLS_BLOOM");
    bloom_percent = bloom && *bloom ? std::clamp(std::atoi(bloom), 0, 100) : 100;
    if (bloom_percent == 0) o_fx_queue = ppc_hook("PostFxManager_Queue", fx_queue);
    else if (bloom_percent < 100) o_bloom = ppc_hook("PostFxBloom_Draw", bloom_draw);
    o_d2a = ppc_hook("D2ATask_Update", every_other<&o_d2a>);
    // Event::MovieTask also draws the movie: it runs every frame (atn::VideoTHP, the decoder, keeps the 30)
    if (tasklog) o_movie_task = ppc_hook("EventMovieTask_Update", [](PPCContext& c) {
#ifdef TLS_STATIC_GAME
        tls_trace::activity_note(tls_trace::MovieUpdate);
#endif
        static uint32_t calls = 0;
        if (calls++ % 60 == 0) std::fprintf(stderr, "task movie: call %u at frame %u\n", calls, g_update);
        o_movie_task(c);
    });
    // atn::VideoTHP's update both steps the movie and draws it: only the step (the decode of the
    // next frame) waits every other frame, so the movie keeps its 30 and shows on every frame
    o_thp_decode = ppc_hook("THPPlayer_DecodeNext", movie_decode);
    o_event = ppc_hook("EventManager_Update", every_other<&o_event>);
    o_title = ppc_hook("NewTitleTask_Update", every_other<&o_title>);
    bool observe_player = objlog != nullptr;
#ifdef TLS_STATIC_GAME
    observe_player |= tls_bench::active;
#endif
    if (observe_player) o_player = ppc_hook("PlayerTask_Update", player_update);
    // Each position matrix the game loads through GXLoadPosMtxImm is named for the renderer's
    // halfway frames (an XF load to 0x1100 just before it, which wiikit's gx reads as the name):
    // the caller, the matrix's address and the caller's r28-r31 (the object it draws, mostly).
    // The same object gets the same name every frame, so its two matrices are paired by name
    // instead of guessed from draws.
    // TLS_MTXLOG=file:FIRST:N logs the loads of frames FIRST..FIRST+N.
    static const bool no_view = std::getenv("TLS_NOVIEW") != nullptr;     // (the camera not sent: build 36's in-between frames)
    static int tag_kind = [] { const char* e = std::getenv("TLS_MTXTAG"); return e ? std::atoi(e) : 2; }();
    static FILE* mtx_log = nullptr;
    static uint32_t mtx_first = 0, mtx_n = 0;
    if (const char* e = std::getenv("TLS_MTXLOG")) {
        std::string a(e); size_t k = a.find(':');
        mtx_log = std::fopen(a.substr(0, k).c_str(), "w");
        if (k != std::string::npos) std::sscanf(a.c_str() + k + 1, "%u:%u", &mtx_first, &mtx_n);
    }
    if (tag_kind || mtx_log)
        o_shape = ppc_hook("Model_DrawShapeMtx", [](PPCContext& c) {
            const auto saved = g_shape;
            g_shape = c.r[4];
#ifdef TLS_PORTABLE
            const auto prior = tls_model::current;
            tls_model::current = {};
            if (tls_refine_motion && (c.lr == 0x8009E11C || c.lr == 0x8009E184))
                tls_model::current = tls_model::lookup(c.r[6], [](uint32_t p) { return ld32(p); });
#endif
            o_shape(c);
#ifdef TLS_PORTABLE
            tls_model::current = prior;
#endif
            g_shape = saved;
        });
    o_d2a_init = ppc_hook("D2ATask_Init", d2a_init);
    o_d2a_draw = ppc_hook("D2ATask_Draw", d2a_draw);
    o_d2a_place = ppc_hook("D2ACommon_Placement", d2a_place);
    o_text = ppc_hook("Text_Draw", text_draw);
    wpad_set_classic_filter([](int chan, ClassicState& st) {
#ifdef TLS_STATIC_GAME
        if (tls_bench::active) {
            const auto& p = tls_bench::route.pad;
            st = chan == 0 ? ClassicState{true, p.buttons, p.lx, p.ly, p.rx} : ClassicState{};
            return;
        }
#endif
        static const bool own = [] { const char* e = std::getenv("TLS_TRIGGERS"); return e && !std::strcmp(e, "own"); }();
        if (!own) trigger_buttons(chan, st);
        if (!crossbow_a) crossbow_buttons(chan, st);
    });
    // TLS_ICONS=a or b: the buttons' pictures as on an Xbox pad where A, or B, confirms; p or q: on a
    // PlayStation pad where the cross, or the circle, confirms
    const Icons icons = icons_mode(icons_env);
    if (icons != Icons::Original) padfilm_ready(icons == Icons::PlayLabel || icons == Icons::PlayPosition);
    icons_install(icons, !crossbow_a);
    if (hints_once || say_log) {
        o_say = ppc_hook("InfoMessage_Play", [](PPCContext& c) { say(c, o_say); });
        o_say_next = ppc_hook("InfoMessage_PlayNext", [](PPCContext& c) { say(c, o_say_next); });
        o_lines_load = ppc_hook("InfoMessage_Load", [](PPCContext& c) { said.forget(); o_lines_load(c); });
    }
    if (icons != Icons::Original || !crossbow_a) o_message = ppc_hook("Message_Find", message_find);
    if (tag_kind || mtx_log)
        o_mtx = ppc_hook("GXLoadPosMtxImm", [](PPCContext& c) {
            uint32_t tag = 0;
            if (tag_kind) {
                // the order among loads of one name is the renderer's to sort out (it pairs by
                // number where the counts agree, else by nearest)
                uint64_t k = (uint64_t)c.lr << 32 ^ c.r[3];
                // Model_DrawShapeMtx's loads: one scratch matrix for every piece of a model drawn
                // through it (a level's sections: 36 one frame, 45 the next), so the shape it draws
                // tells them apart
                bool shape = c.lr == 0x8009BA28 || c.lr == 0x8009BA5C || c.lr == 0x8009BB30;
#ifdef TLS_PORTABLE
                // Both palette paths share scratch matrices across shapes.
                const bool palette = tls_refine_motion && (c.lr == 0x8009BACC || c.lr == 0x8009BB30);
                shape |= palette;
#endif
                if (shape) k = k * 0x9E3779B97F4A7C15ull ^ g_shape;
                if (tag_kind >= 2)
                    for (int r = 31; r >= 28; --r) k = k * 0x9E3779B97F4A7C15ull ^ c.r[r];
#ifdef TLS_PORTABLE
                const auto& model = tls_model::current;
                const bool rigid = tls_refine_motion && c.lr == 0x8009BA28 && c.r[4] == 0;
                const bool anchored = (palette || rigid) && model.owns(c.r[3]);
                // A room and an actor can both own a palette. Preserve the
                // original caller, shape, source and r28-r31 for rigid loads.
                // Only indexed skin needs to match across different shapes.
                if (palette && anchored) k = model.matrix_key(c.r[3]);
#endif
                uint64_t h = k * 0xFF51AFD7ED558CCDull;
                tag = ((uint32_t)(h >> 32) & ~6u) | 1;          // (low bits 01: a position matrix)
                // a figure's bone, of its set of matrices, not a thing's only one (Model_DrawShapeMtx's two loops)
                if (c.lr == 0x8009BACC || c.lr == 0x8009BB30) tag |= 4;
#ifdef TLS_PORTABLE
                // 00 is indexed. 10 at row 0 denotes a rigid piece and at
                // row 3 its companion lighting normal. Older motion mode
                // uses the original 01 position names for every path.
                if (palette && (tag & ~3u)) tag &= ~3u;
                if (rigid || (!tls_classic_motion && c.lr == 0x8009BA5C && c.r[4] == 3))
                    tag = (tag & ~3u) | 2u;
#endif
                st8(0xCC008000, 0x10);                         // XF load to 0x1100: the name, optionally followed by the model origin
#ifdef TLS_PORTABLE
                if (anchored) {
                    st32(0xCC008000, 4u << 16 | 0x1100);
                    st32(0xCC008000, tag);
                    // Include the buffer and skeleton in the pose key too.
                    // A reused instance must never inherit the previous rig.
                    uint64_t id = (uint64_t(model.model) << 32) | model.palette;
                    id = (id * 0x9E3779B97F4A7C15ull ^ model.skeleton) * 0xFF51AFD7ED558CCDull;
                    uint32_t owner = uint32_t(id >> 32);
                    st32(0xCC008000, owner ? owner : 1u);
                    for (const auto word : model.position) st32(0xCC008000, word);
                } else
#endif
                {
                    st32(0xCC008000, 0x1100);
                    st32(0xCC008000, tag);
                }
            }
            // TLS_VIEWSCAN=F1,F2 (debug): the loads of frames F1 and F2 in full, and the memory as of each
            if (static const char* vs = std::getenv("TLS_VIEWSCAN"); vs) {
                static uint32_t f1 = 0, f2 = 0; static bool init = false; static uint32_t dumped = ~0u; static FILE* vf = nullptr;
                if (!init) { std::sscanf(vs, "%u,%u", &f1, &f2); init = true; }
                if (g_update == f1 || g_update == f2) {
                    if (dumped != g_update) {
                        dumped = g_update;
                        char nm[64]; std::snprintf(nm, sizeof nm, "viewscan_%u.mem1", g_update);
                        if (FILE* d = std::fopen(nm, "wb")) { std::fwrite(g_mem + 0x80000000u, 1, 0x1800000, d); std::fclose(d); }
                        std::snprintf(nm, sizeof nm, "viewscan_%u.mem2", g_update);
                        if (FILE* d = std::fopen(nm, "wb")) { std::fwrite(g_mem + 0x90000000u, 1, 0x4000000, d); std::fclose(d); }
                        if (vf) std::fclose(vf);
                        std::snprintf(nm, sizeof nm, "viewscan_%u.txt", g_update);
                        vf = std::fopen(nm, "w");
                    }
                    if (vf) {
                        std::fprintf(vf, "%08X %08X %08X", tag, c.lr, c.r[3]);
                        for (int i = 0; i < 12; ++i) { uint32_t v = ld32(c.r[3] + 4 * i); float x; std::memcpy(&x, &v, 4); std::fprintf(vf, " %.6g", x); }
                        std::fprintf(vf, "\n");
                    }
                }
            }
            // The game's camera (build 37): its view matrix at +0x3AC of the camera object (pointer at
            // -0x6708(r13), 8087EFB8), sent ahead of the frame's first load and again whenever it changes
            // (an XF load of 12 words to 0x1101). The renderer takes everything that stood still in the
            // world to where an in-between camera sees it, all from one camera (the floor's pieces
            // halfwayed one by one did not quite line up: the floor looked choppy while turning).
            if (tag_kind && !no_view) {
                static uint32_t last_upd = ~0u, last_v[12];
                uint32_t cam = ld32(0x8087EFB8), v[12];
                if (cam >= 0x80000000u && cam < 0x81800000u - 0x400 || cam >= 0x90000000u && cam < 0x94000000u - 0x400) {
                    for (int i = 0; i < 12; ++i) v[i] = ld32(cam + 0x3AC + 4 * i);
                    if (g_update != last_upd || std::memcmp(v, last_v, 48) != 0) {
                        last_upd = g_update;
                        std::memcpy(last_v, v, 48);
                        st8(0xCC008000, 0x10);
                        st32(0xCC008000, 0xB << 16 | 0x1101);   // 12 words
                        for (int i = 0; i < 12; ++i) st32(0xCC008000, v[i]);
                    }
                }
            }
            if (mtx_log && g_update >= mtx_first && g_update < mtx_first + mtx_n) {
                auto fl = [&](uint32_t off) { uint32_t v = ld32(c.r[3] + off); float x; std::memcpy(&x, &v, 4); return x; };
                uint32_t f1 = ld32(c.r[1]), f2 = f1 ? ld32(f1) : 0;
                std::fprintf(mtx_log, "%u %08X %08X %08X %u %.3f %.3f %.3f %08X %08X %08X %08X | %08X %08X %08X | %08X %08X %08X %08X | %08X %08X\n", g_update, tag, c.lr, c.r[3], c.r[4], fl(12), fl(28), fl(44), c.r[31], c.r[30], c.r[29], c.r[28],
                             c.r[5], c.r[6], c.r[7], c.r[27], c.r[26], c.r[25], g_shape, f1 ? ld32(f1 + 4) : 0, f2 ? ld32(f2 + 4) : 0);
            }
            if (mtx_log && c.lr == 0x8009BA28 && g_update >= mtx_first && g_update < mtx_first + mtx_n) {
                std::fprintf(mtx_log, "regs %u %08X", g_update, tag);
                for (int r = 14; r <= 30; ++r) std::fprintf(mtx_log, " %08X", c.r[r]);
                std::fprintf(mtx_log, " %08X\n", ld32(c.r[1] + 0x8C));
            }
            o_mtx(c);
        });
    // The texture matrices too (GXLoadTexMtxImm, 3x4 ones to the matrix memory): a reflection's
    // matrix turns with the camera, and left at the real frame's it slid in steps of 30 a second
    // over a surface moving at 60 (the shiny rock and floor by the cave's save point). Low bits 11.
    if (tag_kind)
        o_texmtx = ppc_hook("GXLoadTexMtxImm", [](PPCContext& c) {
            // (and since build 31 the post matrices, ids 64 and up: the second stage of a dual texgen,
            // where the arena floor's rippling light scrolls)
            if (c.r[5] == 0 && (c.r[4] < 0x40 || (c.r[4] >= 0x40 && c.r[4] < 0x7E))) {
                uint64_t k = (uint64_t)c.lr << 32 ^ c.r[3] ^ (uint64_t)c.r[4] << 20;
                for (int r = 31; r >= 28; --r) k = k * 0x9E3779B97F4A7C15ull ^ c.r[r];
                uint32_t tag = (uint32_t)((k * 0xFF51AFD7ED558CCDull) >> 32) | 3;
                st8(0xCC008000, 0x10);
                st32(0xCC008000, 0x1100);
                st32(0xCC008000, tag);
            }
            o_texmtx(c);
        });
    o_language = ppc_hook("Language_Set", language_set);
    o_hbm_create = ppc_hook("HBMRsoCreate", hbm_create);
    o_loading = ppc_hook("LoadingIcon_Show", loading_show);
    if (!std::getenv("TLS_RESET_QUITS")) ppc_hook("OSRestart", restart);
    o_pre = ppc_hook("atnGfx_PreRetrace", [](PPCContext& c) { every_retrace(); ring("pre", c); o_pre(c); });
    if (want_fps == 60) rt_log("tls: 60 frames a second (the slow motion experiment), the speed halved");
    o_post = ppc_hook("atnGfx_PostRetrace", post_retrace);
    // The game plays with the Classic Controller (or the Remote and Nunchuk,
    // which wiikit has no Nunchuk for); it learns of controllers from KPAD's
    // connect callback, which wiikit calls for a game of the Classic.
    wpad_set_classic(true);
    // Always timed (one log line a burst): the equipment textures composed when a menu opens, and
    // how much of it was the wait for the renderer's draw-done. TLS_HITCH logs each one.
    if (hitch_on) std::thread(hitch_watch).detach();
    o_drawdone = ppc_hook("GXDrawDone", [](PPCContext& c) { int64_t t = now_us(); o_drawdone(c); g_t_dd += now_us() - t; });
    static const bool dxt_old = std::getenv("TLS_DXTOLD") != nullptr;     // the game's own encoder
    if (dxt_old) o_cmpr = ppc_hook("atnTex_CompressCopy", [](PPCContext& c) { int64_t t = now_us(); o_cmpr(c); g_t_cmpr += now_us() - t; });
    else o_cmpr = ppc_hook("atnTex_CompressCopy", compress_copy);
    o_setcam = ppc_hook("atnGfx_SetCamera", set_camera);
    o_composite = ppc_hook("atnTex_Composite", [](PPCContext& c) {
        int64_t t0 = now_us();
        g_t_copy = g_t_unswz = g_t_dd = g_t_cmpr = 0;
        // Build 48: an outfit is three of these in a row, the last reading back its own copies and
        // the second's (each mip level's): all in one trip. TLS_READBACK1=1: one by one, as before.
        static const bool one_by_one = std::getenv("TLS_READBACK1") != nullptr;
        gx_copy_batch(!one_by_one);
        o_composite(c);
        gx_copy_batch(false);
        int64_t all = now_us() - t0;
        g_burst.add(all);
        if (hitch_on)
            rt_log("hitch: an equipment texture composed in %.1f ms (draw-done wait %.1f, GPU copy back %.1f, unswizzle %.1f, compress %.1f, the rest %.1f)",
                   all / 1000.0, g_t_dd / 1000.0, g_t_copy / 1000.0, g_t_unswz / 1000.0, g_t_cmpr / 1000.0,
                   (all - g_t_dd - g_t_copy - g_t_unswz - g_t_cmpr) / 1000.0);
    });
    if (!gfxtrace) return;
    o_bp = ppc_hook("atnGfx_BreakPtCallback", [](PPCContext& c) { ring("bp", c); o_bp(c); ring("bp>", c); });
}

RtGameLayer layer("The Last Story", install);

}  // namespace

#ifdef TLS_STATIC_GAME
void tls_android_timing(bool native60) {
    // The PC launcher supplies these through TLS_COUNTERS60. Keep the same
    // small allowlist as config/counters60.txt for the pinned US translation.
    // The other instrumented increments include audio and I/O bookkeeping.
    constexpr uint32_t counters[] = {
        13, 376, 379, 418, 419, 427, 715, 721, 733, 1418, 1421, 1468, 1504, 1912
    };
    static_assert(std::size(counters) == 14 && std::ranges::max(counters) < kSites);
    std::memset(site_halved, 0, sizeof site_halved);
    if (native60) for (const uint32_t site : counters) site_halved[site] = 1;
    any_halved = native60;
    native_halves = native60;
    ticks_per_step = native60 ? 2 : 1;
    want_fps = native60 ? 60u : 30u;
    g_tls_speed = native60 ? 0.5 : 1.0;
}
#endif

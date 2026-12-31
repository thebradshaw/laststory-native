#include "pixel_trace.h"
#include "gles.h"
#include "shaders.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <utility>
#include <vector>

int gx_shader_words(const uint32_t* bp, const uint32_t* xf, uint8_t vflags, uint32_t* out);

namespace {
// Only the request and the formatted report cross threads. Never hold the
// UI mutex while issuing GL commands or waiting for the readback.
std::mutex mutex;
std::atomic<bool> queued{false};
struct Request { float x, y; uint64_t id; } request{};
std::string report;
void publish(uint64_t id, std::string text) {
    std::lock_guard lock(mutex);
    if (id == request.id) report = std::move(text);
}

// Keep up to 4094 events between the previous and current XFB images.
// The per-event copy stays on the GPU. A single read at the end avoids
// synchronising with the driver after every primitive on tiled hardware.
constexpr int tile = 5, across = 64, side = tile * across, limit = across * across;
enum Kind { Start, Draw, Clear, End };
struct Event {
    Kind kind;
    GLuint program;
    unsigned draw, mode, depth, alpha, pixel, test, tev, count;
    unsigned projection, used, color_path;
    struct { uint32_t image, mode0, mode1; } maps[8];
    uint32_t words[96]; // GX_KEY_WORDS in gxshader.cpp
};
struct Capture {
    GLuint atlas = 0;
    uint64_t id = 0;
    int px, py, left, top, w, h;
    unsigned draws = 0;
    bool truncated = false;
    std::vector<Event> events;
} trace; // renderer thread only

Event* sample(GLuint efb, Kind kind) {
    const int n = (int)trace.events.size();
    if (n >= limit - 1 && kind != End) {
        trace.truncated = true;
        return nullptr;
    }
    glCopyImageSubData(efb, GL_TEXTURE_2D, 0, trace.left, trace.top, 0,
                       trace.atlas, GL_TEXTURE_2D, 0, n % across * tile, n / across * tile, 0,
                       trace.w, trace.h, 1);
    auto& event = trace.events.emplace_back();
    event.kind = kind;
    return &event;
}

struct Pixel { uint8_t r, g, b, a; };
static_assert(sizeof(Pixel) == 4);
unsigned rgba(Pixel p) {
    return (unsigned(p.r) << 24) | (unsigned(p.g) << 16) | (unsigned(p.b) << 8) | p.a;
}
bool marked(Pixel p) {
    return std::max({p.r,p.g,p.b}) < 32 || p.b > std::max(p.r,p.g) + 48;
}
int brightness(Pixel p) { return (p.r + 2*p.g + p.b) / 4; }

std::string finish() {
    std::vector<Pixel> pixels(side * side);
    GLint pack = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    constexpr GLenum fields[] = {GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
    GLint saved[4];
    for (int i = 0; i < 4; ++i) {
        glGetIntegerv(fields[i], saved+i);
        glPixelStorei(fields[i], i == 0 ? 4 : 0);
    }
    glGetTextureImage(trace.atlas, 0, GL_RGBA, GL_UNSIGNED_BYTE, side * side * 4, pixels.data());
    for (int i = 0; i < 4; ++i) glPixelStorei(fields[i], saved[i]);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    if (glGetError() != GL_NO_ERROR) return "Pixel trace unavailable. A graphics error occurred during capture.";

    const int last = (int)trace.events.size() - 1;
    auto color = [&](int i, int x, int y) {
        return pixels[(i / across * tile + y) * side + i % across * tile + x];
    };
    // Fingertips and the bilinear presentation blit make it difficult to
    // land on a single speck. State explicitly if the sampled point moved.
    const int cx = trace.px - trace.left, cy = trace.py - trace.top;
    int sx = cx, sy = cy, distance = 100;
    for (int y = 0; y < trace.h; ++y)
        for (int x = 0; x < trace.w; ++x) {
            int d = (cx-x)*(cx-x) + (cy-y)*(cy-y);
            if (d < distance && marked(color(last,x,y))) {
                sx = x;
                sy = y;
                distance = d;
            }
        }
    auto at = [&](int i) { return color(i, sx, sy); };
    std::string text;
    auto print = [&](const char* fmt, auto... args) {
        char buf[256];
        std::snprintf(buf, sizeof buf, fmt, args...);
        text += buf;
    };
    print("EFB tap (%d,%d) %08X  sampled (%d,%d) %08X RGBA\n%u draws",
          trace.px, trace.py, rgba(color(last,cx,cy)), trace.left+sx, trace.top+sy,
          rgba(at(last)), trace.draws);
    if (trace.truncated) text += " (history truncated)";
    if (distance == 100) text += "  no black or blue pixel near tap";
    text += "\n";
    // A ranking aid, not proof of causation. Prefer a transition into
    // black/blue in the last scene pass. Show other changes for comparison.
    int best = -1, score = -10000;
    int surface = -1, surface_score = -10000;
    std::vector<int> changes;
    for (int i = 1; i < last; ++i) {
        Pixel a = at(i-1), b = at(i);
        if (rgba(a) == rgba(b)) continue;
        changes.push_back(i);
        if (trace.events[i].kind == Clear) {
            if ((rgba(a) >> 8) != (rgba(b) >> 8)) { best = -1; score = -10000; }
            continue;
        }
        if ((rgba(a) >> 8) == (rgba(b) >> 8)) continue;
        int value = brightness(a) - brightness(b) + (marked(b) ? 256 : 0)
                  + (marked(b) && !marked(a) ? 512 : 0) + b.b - std::max(b.r,b.g);
        if (value > score) { score = value; best = i; }
        // An EFB copy and clear can separate a visible surface from the
        // final grading pass. Keep the most relevant 3-D material as well.
        const auto& event = trace.events[i];
        if (!event.projection) {
            const int rank = value + (event.used ? 64 : 0) + (event.depth & 16 ? 32 : 0);
            if (rank >= surface_score) { surface = i; surface_score = rank; }
        }
    }
    print("Start %08X  %u changes\n", rgba(at(0)), (unsigned)changes.size());
    auto describe = [&](const char* label, int index) {
        const Event& e = trace.events[index];
        print("%s draw %u program %u  %08X -> %08X  RGB %s\nGX words", label, e.draw, e.program,
              rgba(at(index-1)), rgba(at(index)),
              e.color_path == 2 ? "Highlights" : e.color_path == 1 ? "Precise" : "Original");
        for (unsigned i = 0; i < e.count; ++i) print(" %08X", e.words[i]);
        text += e.projection ? "\nOrtho" : "\nPerspective";
        for (unsigned i = 0; i < 8; ++i) {
            if (!(e.used & (1u << i))) continue;
            const auto& map = e.maps[i];
            print("  T%u %ux%u F%X %06X/%06X", i, (map.image & 1023) + 1,
                  ((map.image >> 10) & 1023) + 1, map.image >> 20, map.mode0, map.mode1);
        }
        text += "\n";
    };
    if (best >= 0) describe("Candidate", best);
    if (surface >= 0 && surface != best) describe("Surface", surface);
    // Keep both candidate events even in a heavily overdrawn area.
    const int skip = std::max(0, (int)changes.size() - 24);
    if (skip) text += "Earlier events omitted\n";
    for (int i = 0; i < (int)changes.size(); ++i) {
        const int k = changes[i];
        if (i < skip && k != best && k != surface) continue;
        const Event& e = trace.events[k];
        if (e.kind == Clear) print("Clear  %08X\n", rgba(at(k)));
        else print("D%u P%u %08X  TEV %u Z %X blend %X DA %X PE %X AT %X\n",
                   e.draw, e.program, rgba(at(k)), e.tev, e.depth, e.mode, e.alpha, e.pixel, e.test);
    }
    if (rgba(at(last)) != rgba(at(last-1))) text += "Pixel also changed outside captured draws.\n";
    return text;
}
} // namespace

void tls_trace_request(float x, float y) {
    std::lock_guard lock(mutex);
    request = {x, y, request.id+1};
    report.clear();
    queued.store(true, std::memory_order_release);
}

std::string tls_trace_report() {
    std::lock_guard lock(mutex);
    return report;
}

void tls_trace_frame(GLuint efb, int x, int y, int width, int height) {
    if (trace.atlas) {
        sample(efb, End);
        publish(trace.id, finish());
        glDeleteTextures(1, &trace.atlas);
        trace = {};
    }
    if (!queued.load(std::memory_order_acquire)) return;
    Request r;
    {
        std::lock_guard lock(mutex);
        r = request;
        queued.store(false, std::memory_order_relaxed);
    }
    if (!std::isfinite(r.x) || !std::isfinite(r.y) || x < 0 || y < 0 || width < 1 || height < 1 || !efb) {
        publish(r.id, "Pixel trace unavailable. Invalid picture bounds.");
        return;
    }
    GLint old = 0, w = 0, h = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &old);
    glBindTexture(GL_TEXTURE_2D, efb);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
    glBindTexture(GL_TEXTURE_2D, old);
    if (x > w-width || y > h-height) {
        publish(r.id, "Pixel trace unavailable. Picture outside the colour buffer.");
        return;
    }
    trace.id = r.id;
    trace.px = x + std::min(width-1, int(std::clamp(r.x, 0.f, 1.f) * width));
    trace.py = y + std::min(height-1, int(std::clamp(r.y, 0.f, 1.f) * height));
    trace.w = std::min(tile, width);
    trace.h = std::min(tile, height);
    trace.left = std::clamp(trace.px - tile/2, x, x+width-trace.w);
    trace.top = std::clamp(trace.py - tile/2, y, y+height-trace.h);
    glGenTextures(1, &trace.atlas);
    glTextureStorage2D(trace.atlas, 1, GL_RGBA8, side, side);
    if (!trace.atlas || glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &trace.atlas);
        trace = {};
        publish(r.id, "Pixel trace unavailable. Could not start the capture.");
        return;
    }
    trace.events.reserve(limit);
    sample(efb, Start);
}

void tls_trace_draw(GLuint efb, const uint32_t* bp, const uint32_t* xf, uint8_t vflags, GLuint prog) {
    if (!trace.atlas) return;
    ++trace.draws;
    auto* e = sample(efb, Draw);
    if (!e) return;
    e->program = prog;
    e->draw = trace.draws;
    e->depth = bp[0x40];
    e->mode = bp[0x41];
    e->alpha = bp[0x42];
    e->pixel = bp[0x43];
    e->test = bp[0xF3];
    e->tev = 1 + ((bp[0] >> 10) & 15);
    e->projection = xf[0x1026];
    e->color_path = tls_color_flags(bp, xf);
    for (unsigned i = 0; i < e->tev; ++i) {
        const uint32_t t = bp[0x28 + i/2] >> (12 * (i & 1));
        if (t & 0x40) e->used |= 1u << (t & 7);
    }
    const auto indirect = std::min(4u, (bp[0] >> 16) & 7);
    for (unsigned i = 0; i < indirect; ++i) e->used |= 1u << ((bp[0x27] >> (6*i)) & 7);
    for (unsigned i = 0; i < 8; ++i) {
        if (!(e->used & (1u << i))) continue;
        const unsigned off = (i & 3) + (i >= 4 ? 0x20 : 0);
        e->maps[i] = {bp[0x88 + off], bp[0x80 + off], bp[0x84 + off]};
    }
    e->count = gx_shader_words(bp, xf, vflags, e->words);
}
void tls_trace_clear(GLuint efb) {
    if (trace.atlas) sample(efb, Clear);
}

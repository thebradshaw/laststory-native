// Exercise both real GLES contexts on Mesa. Inject a blocked flip, a failed
// flip and context / surface setup failures at the EGL boundary.
#include "presenter.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
bool tls_trial_active() { return false; }

namespace {
const auto renderer = std::this_thread::get_id();
EGLDisplay display;
EGLSurface window;
EGLContext context;
EGLConfig config;
bool simulate_priority = false, deny_priority = false;
unsigned priority_requests = 0;
bool reject_context = false, reject_worker = false, reject_pbuffer = false, unshared = false;
std::atomic<int> fences{0};
GLuint textures[8], fbo;
constexpr int source_w = 1920, source_h = 1344; // 640 x 448 at 3x
int width, height;
std::mutex gate;
std::condition_variable changed;
bool blocked = true;
std::vector<int> seen;

void new_window(int w, int h) {
    width = w;
    height = h;
    const EGLint attrs[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
    auto next = eglCreatePbufferSurface(display, config, attrs);
    assert(next && eglMakeCurrent(display, next, next, context));
    if (window) assert(eglDestroySurface(display, window));
    window = next;
}

void restored(TlsPresenter& p) {
    assert(!p.active() && !p.failed() && p.restored());
    assert(fences == 0);
    assert(eglGetCurrentDisplay() == display && eglGetCurrentContext() == context);
    assert(eglGetCurrentSurface(EGL_DRAW) == window && eglGetCurrentSurface(EGL_READ) == window);
    assert(glGetError() == GL_NO_ERROR);
}

void failed_swap(TlsPresenter& p) {
    const auto deadline = Clock::now() + 5s;
    while (!p.failed() && Clock::now() < deadline) std::this_thread::sleep_for(1ms);
    assert(p.failed() && !p.take().output.frames);
    assert(p.stop());
    restored(p);
}

int submit(TlsPresenter& p, int id) {
    assert(p.active() && !p.failed() && !p.synced());
    assert(eglGetCurrentContext() == context && eglGetCurrentSurface(EGL_DRAW) != window);
    const int k = p.acquire();
    assert(k >= 0 && k < 8);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[k], 0);
    assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    // Render the ID into every pixel. Wii row zero (blue) should be on top.
    glDisable(GL_SCISSOR_TEST);
    glClearColor(id / 255.f, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, source_h / 2, source_w, source_h / 2);
    glClearColor(id / 255.f, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    assert(glGetError() == GL_NO_ERROR);
    // No CPU readback or glFinish on the producer. Sync is up to the presenter.
    p.enqueue(k, textures[k], source_w, source_h, id % 2 == 0, id % 2 != 0, id % 3 ? 480 : 360);
    return k;
}

int check_window() {
    GLint read;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    std::vector<unsigned char> rgba(width * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    assert(glGetError() == GL_NO_ERROR);
    const int id = rgba[(height / 2 * width + width / 2) * 4];
    assert(id > 0);
    // The first window is wider than 16:9, its replacement is taller than
    // 4:3. Test the centered screen and the narrower 360-line active region.
    const int screen_w = width == 192 ? (id % 2 ? 128 : 96) : 96;
    const int screen_h = width == 192 ? 72 : (id % 2 ? 54 : 72);
    const int left = (width - screen_w) / 2;
    const int bottom = (height - (id % 3 ? screen_h : screen_h * 3 / 4)) / 2;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto* rgb = &rgba[4 * (x + y * width)];
            if (x < left || x >= width-left || y < bottom || y >= height-bottom)
                assert(!rgb[0] && !rgb[1] && !rgb[2]);
            else {
                assert(rgb[0] == id);
                assert(rgb[1] == (y < height/2 ? 255 : 0) && rgb[2] == 255-rgb[1]);
            }
        }
    }
    return id;
}

// Collect samples concurrently, including intervals crossing take() calls.
void drain(TlsPresenter& p, unsigned frames, unsigned middle, unsigned intervals, bool stalled = false) {
    const auto limit = Clock::now() + 5s;
    double longest = 0;
    while (frames) {
        assert(!p.failed() && Clock::now() < limit);
        auto sample = p.take();
        const auto& s = sample.output;
        assert(!sample.hz && !sample.display.intervals && !sample.display.unavailable); // Mesa, no Android timestamps
        assert(s.frames <= frames && s.middle <= middle && s.intervals <= intervals);
        assert(!s.dropped && s.peak_queue <= 3);
        if (s.frames) {
            assert(sample.present > 0ns);
            assert(s.high_priority == (simulate_priority && !deny_priority && p.gpu_pacing()));
        }
        longest = std::max(longest, s.max_swap_ms);
        frames -= s.frames;
        middle -= s.middle;
        intervals -= s.intervals;
        if (frames) std::this_thread::sleep_for(1ms);
    }
    assert(!middle && !intervals);
    if (stalled) assert(longest >= 30);
}
}

extern "C" {
decltype(glFenceSync) __real_glFenceSync;
decltype(glDeleteSync) __real_glDeleteSync;
GLsync __wrap_glFenceSync(GLenum condition, GLbitfield flags) {
    auto sync = __real_glFenceSync(condition, flags);
    if (sync) ++fences;
    return sync;
}
void __wrap_glDeleteSync(GLsync sync) {
    assert(sync && --fences >= 0);
    __real_glDeleteSync(sync);
}
decltype(eglQueryString) __real_eglQueryString;
decltype(eglQueryContext) __real_eglQueryContext;
const char* __wrap_eglQueryString(EGLDisplay d, EGLint name) {
    if (simulate_priority && name == EGL_EXTENSIONS)
        return "EGL_IMG_context_priority2 EGL_IMG_context_priority EGL_OTHER";
    return __real_eglQueryString(d, name);
}
EGLBoolean __wrap_eglQueryContext(EGLDisplay d, EGLContext ctx, EGLint name, EGLint* val) {
    if (simulate_priority && name == EGL_CONTEXT_PRIORITY_LEVEL_IMG) {
        assert(!deny_priority);
        *val = EGL_CONTEXT_PRIORITY_HIGH_IMG;
        return EGL_TRUE;
    }
    return __real_eglQueryContext(d, ctx, name, val);
}
decltype(eglCreateContext) __real_eglCreateContext;
decltype(eglSwapBuffers) __real_eglSwapBuffers;
decltype(eglMakeCurrent) __real_eglMakeCurrent;
decltype(eglCreatePbufferSurface) __real_eglCreatePbufferSurface;
EGLBoolean __wrap_eglMakeCurrent(EGLDisplay d, EGLSurface draw, EGLSurface read, EGLContext c) {
    if (reject_worker && draw && std::this_thread::get_id() != renderer) return EGL_FALSE;
    return __real_eglMakeCurrent(d, draw, read, c);
}
EGLSurface __wrap_eglCreatePbufferSurface(EGLDisplay d, EGLConfig cfg, const EGLint* attribs) {
    if (reject_pbuffer) return EGL_NO_SURFACE;
    return __real_eglCreatePbufferSurface(d, cfg, attribs);
}
EGLContext __wrap_eglCreateContext(EGLDisplay d, EGLConfig cfg, EGLContext shared, const EGLint* attribs) {
    if (reject_context) return EGL_NO_CONTEXT;
    if (simulate_priority && attribs && attribs[2] == EGL_CONTEXT_PRIORITY_LEVEL_IMG) {
        ++priority_requests;
        assert(attribs[3] == EGL_CONTEXT_PRIORITY_HIGH_IMG);
        if (deny_priority) return EGL_NO_CONTEXT;
        const EGLint ordinary[] = {attribs[0], attribs[1], EGL_NONE};
        return __real_eglCreateContext(d, cfg, shared, ordinary);
    }
    if (unshared) shared = EGL_NO_CONTEXT;
    return __real_eglCreateContext(d, cfg, shared, attribs);
}
EGLBoolean __wrap_eglSwapBuffers(EGLDisplay d, EGLSurface s) {
    assert(d == display && s == window && eglGetCurrentSurface(EGL_DRAW) == s);
    assert(std::this_thread::get_id() != renderer && eglGetCurrentContext() != context);
    const int id = check_window();
    {
        std::unique_lock lock(gate);
        seen.push_back(id);
        changed.notify_all();
        assert(changed.wait_for(lock, 5s, [] { return !blocked; }));
    }
    if (id == 31) return __real_eglSwapBuffers(d, EGL_NO_SURFACE);
    return __real_eglSwapBuffers(d, s);
}
}

int main() {
    TlsPresenter p;
    const bool adaptive = !std::getenv("TLS_FIXED_PRESENTER");
    assert(!p.active() && !p.start());
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, nullptr, nullptr));
    const EGLint attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLint n;
    assert(eglChooseConfig(display, attrs, &config, 1, &n) && n);
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    assert(context);
    new_window(192, 72);
    glGenFramebuffers(1, &fbo);
    glGenTextures(8, textures);
    for (auto texture : textures) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, source_w, source_h);
    }

    // Simulate the extension at the EGL boundary while preserving both
    // real Mesa contexts. Denial must fall back to a working presenter.
    simulate_priority = true;
    deny_priority = true;
    assert(p.start() && p.gpu_pacing() == adaptive);
    assert(priority_requests == unsigned(adaptive));
    assert(p.stop());
    restored(p);
    deny_priority = false;
    assert(p.start());
    assert(priority_requests == 2 * unsigned(adaptive));
    submit(p, 1);
    {
        std::unique_lock lock(gate);
        assert(changed.wait_for(lock, 5s, [] { return !seen.empty(); }));
    }
    // Stall inside the worker's swap, then force three full rings of reuse
    // without allowing the worker to consume any pending textures.
    const auto release = Clock::now() + 35ms;
    int uses[8]{};
    for (int id = 2; id <= 25; ++id) ++uses[submit(p, id)];
    assert(*std::max_element(uses, uses + 8) >= 3);
    const auto queued = p.take().output;
    assert(!queued.frames && queued.dropped == 21 && queued.peak_queue == 3);
    std::this_thread::sleep_until(release);
    {
        std::lock_guard lock(gate);
        blocked = false;
        changed.notify_all();
    }
    // A blocked worker used to strip every midpoint. Both modes have
    // the same cap and exactly the same drop count. Only the survivors differ.
    assert(queued.consecutive_skips == 20);
    assert(p.adaptive() == adaptive);
    drain(p, 4, adaptive ? 1 : 0, 3, true);
    for (int id = 26; id <= 28; ++id) submit(p, id);
    drain(p, 3, 2, 3);
    assert(p.stop());
    restored(p);
    assert((seen == std::vector<int>{1, adaptive ? 23 : 21, adaptive ? 24 : 23, 25, 26, 27, 28}));

    simulate_priority = false;
    new_window(96, 108);
    reject_context = true;
    assert(!p.start());
    reject_context = false;
    restored(p);
    reject_worker = true; // fail after the renderer has moved off the original window
    assert(!p.start());
    reject_worker = false;
    restored(p);
    unshared = true;
    assert(!p.start());
    unshared = false;
    restored(p);
    assert(p.start());
    submit(p, 30);
    drain(p, 1, 1, 0);
    {
        std::lock_guard lock(gate);
        blocked = true;
    }
    submit(p, 31);
    {
        std::unique_lock lock(gate);
        assert(changed.wait_for(lock, 5s, [] { return seen.back() == 31; }));
    }
    // Pending pictures must retire their fences on failure and must never
    // leak through to the next window or contribute to its frame counts.
    submit(p, 34);
    submit(p, 35);
    submit(p, 36);
    {
        std::lock_guard lock(gate);
        blocked = false;
        changed.notify_all();
    }
    failed_swap(p);
    assert(p.start());
    p.enqueue(p.acquire(), 0, source_w, source_h, false); // invalid blit
    failed_swap(p);
    reject_pbuffer = true; // exercise surfaceless rendering on window-only configs
    assert(p.start());
    assert(eglGetCurrentSurface(EGL_DRAW) == EGL_NO_SURFACE);
    submit(p, 32);
    drain(p, 1, 1, 0);
    assert(p.stop());
    restored(p);
    assert((seen == std::vector<int>{1, adaptive ? 23 : 21, adaptive ? 24 : 23, 25, 26, 27, 28, 30, 31, 32}));
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(8, textures);
    assert(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    assert(eglDestroyContext(display, context) && eglDestroySurface(display, window));
    assert(eglTerminate(display));
    std::puts("PASS   threaded EGL presentation, 3x pixels, stalled swaps, ring reuse, failure and resume");
}

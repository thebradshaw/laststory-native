#pragma once
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#ifdef __ANDROID__
#include <pthread.h>
#endif

// One shared ES context and one outstanding compile. The renderer alone owns
// the source map, counters and candidate selection. A worker receives a copy
// of the source and publishes a new, immutable program behind a GPU fence.
// No SDL calls, window surfaces, gameplay state or waits on the render path.
class TlsShaderAsync {
    using Compile = GLuint (*)(const std::string&);
    struct Candidate {
        const std::string* source;
        unsigned hits;
    };
    // The renderer only inserts into programs_by_source. Rehashing preserves
    // pointers to its entries. Every GX key for a source uses the same slot.
    std::unordered_map<GLuint*, Candidate> pending;
    unsigned recurring = 0;
    GLuint* current = nullptr;
    std::thread worker;
    std::mutex mutex;
    std::condition_variable wake;
    std::string request;
    bool started = false, shared = false, stop = false;
    GLuint linked = 0;
    GLsync fence = nullptr;
    std::atomic<bool> done{false};
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;

    void run(GLuint probe, Compile compile) {
#ifdef __ANDROID__
        pthread_setname_np(pthread_self(), "TLS shader");
#endif
        bool bound = eglBindAPI(EGL_OPENGL_ES_API) &&
                     eglMakeCurrent(display, surface, surface, context);
        {
            std::lock_guard lock(mutex);
            shared = bound && glIsProgram(probe);
            started = true;
        }
        wake.notify_one();
        while (shared) {
            std::string source;
            {
                std::unique_lock lock(mutex);
                wake.wait(lock, [&] { return stop || !request.empty(); });
                if (stop) break;
                source.swap(request);
            }
            linked = compile(source);
            if (linked) {
                fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
                if (fence) glFlush();
                else {
                    glDeleteProgram(linked);
                    linked = 0;
                }
            }
            done.store(true, std::memory_order_release);
        }
        // A quit can race the last compilation. No result is published after
        // shutdown begins. The worker can delete it even on a suspended app.
        if (done.load(std::memory_order_acquire)) {
            if (fence) glDeleteSync(fence);
            if (linked) glDeleteProgram(linked);
        }
        if (bound) eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglReleaseThread();
    }

public:
    unsigned promoted = 0, failed = 0;
    ~TlsShaderAsync() { shutdown(); }
    bool active() const { return shared; }
    bool complete() const { return done.load(std::memory_order_acquire); }

    bool start(GLuint probe, Compile compile) {
        if (active()) return true;
        display = eglGetCurrentDisplay();
        const EGLContext renderer = eglGetCurrentContext();
        EGLint id = 0, count = 0, surfaces = 0;
        if (!probe || !renderer || !display || !eglQueryContext(display, renderer, EGL_CONFIG_ID, &id))
            return false;
        EGLConfig config = nullptr;
        const EGLint match[] = { EGL_CONFIG_ID, id, EGL_NONE };
        const EGLint attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
        if (!eglChooseConfig(display, match, &config, 1, &count) || !count ||
            !eglGetConfigAttrib(display, config, EGL_SURFACE_TYPE, &surfaces))
            return false;
        context = eglCreateContext(display, config, renderer, attrs);
        if (!context) { eglGetError(); return false; }
        if (surfaces & EGL_PBUFFER_BIT) {
            const EGLint size[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
            surface = eglCreatePbufferSurface(display, config, size);
            if (!surface) eglGetError();  // The worker can try surfaceless.
        }
        glFlush();
        started = stop = false;
        try {
            worker = std::thread(&TlsShaderAsync::run, this, probe, compile);
        } catch (const std::system_error&) {
            shutdown();
            return false;
        }
        {
            std::unique_lock lock(mutex);
            wake.wait(lock, [&] { return started; });
        }
        if (!shared) shutdown();
        return shared;
    }

    // Record once per learned source, then count uses across its alias keys.
    // One-off effects are already persisted for the next start. Spend CPU
    // time on the most repeated stand-in before rarer materials.
    void learned(const std::string& source, GLuint& slot) {
        if (shared) pending.emplace(&slot, Candidate{&source, 1});
    }
    void seen(GLuint* slot) {
        // One real/mid pair is not a recurring effect. Keep the idle boundary
        // O(1) even after encountering many such one-off shaders.
        if (auto it = pending.find(slot); it != pending.end() && ++it->second.hits == 3)
            ++recurring;
    }

    // Only after all real and interpolated draws for this frame have finished.
    void boundary() {
        if (current) {
            if (!complete()) return;
            if (fence) {
                const auto status = glClientWaitSync(fence, 0, 0);
                if (status == GL_TIMEOUT_EXPIRED) return;
                glDeleteSync(fence);
                fence = nullptr;
                if (status == GL_WAIT_FAILED) {
                    glDeleteProgram(linked);
                    linked = 0;
                }
            }
            if (linked) {
                *current = linked;
                ++promoted;
            } else ++failed; // Keep the stand-in and do not retry in a loop.
            current = nullptr;
            linked = 0;
            done.store(false, std::memory_order_release);
        }
        if (!recurring) return;
        auto best = pending.end();
        unsigned hits = 2;
        for (auto it = pending.begin(); it != pending.end(); ++it)
            if (it->second.hits > hits) { hits = it->second.hits; best = it; }
        if (best == pending.end()) return;
        current = best->first;
        {
            std::lock_guard lock(mutex);
            request = *best->second.source;
        }
        pending.erase(best);
        --recurring;
        wake.notify_one();
    }

    void shutdown() {
        if (worker.joinable()) {
            {
                std::lock_guard lock(mutex);
                stop = true;
            }
            wake.notify_one();
            worker.join();
        }
        if (context) eglDestroyContext(display, context);
        if (surface) eglDestroySurface(display, surface);
        context = EGL_NO_CONTEXT;
        surface = EGL_NO_SURFACE;
        linked = 0;
        fence = nullptr;
        current = nullptr;
        shared = false;
        done = false;
        request.clear();
        pending.clear();
        recurring = 0;
    }
};

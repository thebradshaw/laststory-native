#pragma once
#include "display_clock.h"
#ifdef TLS_DEVICE_WIIKIT
#include "play_pause.h"
#endif
#include "frame_selection.h"
#include "trace_scenes.h"
#include <cstdlib>
#include "perf.h"
#include "presentation_time.h"
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <system_error>
#include <utility>
#ifdef __ANDROID__
#include <pthread.h>
#endif

// The SDL thread owns the renderer and lifecycle. Only the worker touches
// the window while active. Nothing on the worker calls SDL or reads game
// state. In particular it cannot take SDL's Android activity lock on pause.
class TlsPresenter {
    using Clock = std::chrono::steady_clock;
public:
    struct Report {
        TlsOutputStats output{};
        Clock::duration present{};
        TlsDisplaySample display{};
        double hz = 0;

        // May straddle a handover to the single-context path. The renderer
        // still owns the shader, interpolation and total drop counters.
        void merge(TlsOutputStats& s, TlsFramePerf& perf) const {
            perf.present += present;
            s.frames += output.frames;
            s.steady_frames += output.steady_frames;
            s.aligned_frames += output.aligned_frames;
            s.peak_cushion_us = std::max(s.peak_cushion_us, output.peak_cushion_us);
            s.steady_hold = output.steady_hold;
            s.middle += output.middle;
            s.intervals += output.intervals;
            s.short_intervals += output.short_intervals;
            s.late_intervals += output.late_intervals;
            s.error_ms += output.error_ms;
            s.gaps += output.gaps;
            s.max_swap_ms = std::max(s.max_swap_ms, output.max_swap_ms);
            s.max_gap_ms = std::max(s.max_gap_ms, output.max_gap_ms);
            s.peak_queue = std::max(s.peak_queue, output.peak_queue);
            s.scheduled += output.scheduled;
            s.thread_drops += output.dropped;
            s.adaptive = output.adaptive;
            s.pair_pacing = output.pair_pacing;
            s.gpu_pacing = output.gpu_pacing;
            s.transitions = output.transitions;
            s.midpoint_pacing = output.midpoint_pacing;
            s.protect_targets = output.protect_targets;
            s.high_priority = output.high_priority;
            s.fence_checks += output.fence_checks;
            s.fence_pending += output.fence_pending;
            s.spaced += output.spaced;
            s.recovered += output.recovered;
            s.prepared += output.prepared;
            s.consecutive_skips += output.consecutive_skips;
            s.matched_hz = output.matched_hz;
            s.scanout = display;
            s.refresh_hz = hz;
        }
    };

    TlsPresenter() = default;
    TlsPresenter(const TlsPresenter&) = delete;
    TlsPresenter& operator=(const TlsPresenter&) = delete;
    ~TlsPresenter() { stop(); }

    // Called only on the renderer, with SDL's original context current.
    bool start() {
        if (active()) return !failed();
        fault = nullptr;
        follow = !std::getenv("TLS_FIXED_PRESENTER");
        overlap = follow && !std::getenv("TLS_016_GPU") && !std::getenv("TLS_015_TIMING");
        transitions = overlap && !std::getenv("TLS_017_PACING");
        midpoint_pacing = transitions && !std::getenv("TLS_018_PACING");
        protect_targets = transitions && !std::getenv("TLS_020_TARGETS");
        priority = false;
        evicted = burst_pending = false;
        restored_window = true;
        dpy = eglGetCurrentDisplay();
        renderer = eglGetCurrentContext();
        window = eglGetCurrentSurface(EGL_DRAW);
        if (!dpy || !renderer || !window || window != eglGetCurrentSurface(EGL_READ))
            return reject("no current EGL window");
        EGLint id = 0, n = 0, surfaces = 0;
        if (!eglQuerySurface(dpy, window, EGL_CONFIG_ID, &id))
            return reject("window configuration");
        EGLConfig config = nullptr;
        const EGLint match[] = {EGL_CONFIG_ID, id, EGL_NONE};
        if (!eglChooseConfig(dpy, match, &config, 1, &n) || !n ||
            !eglGetConfigAttrib(dpy, config, EGL_SURFACE_TYPE, &surfaces))
            return reject("matching EGL configuration");
        const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        // Allow the small window blit to run ahead of future game
        // draws. Its texture dependency is still ordered by glWaitSync.
        // Some drivers expose the extension but deny high priority.
        if (overlap && supports_priority(eglQueryString(dpy, EGL_EXTENSIONS))) {
            const EGLint attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3,
                EGL_CONTEXT_PRIORITY_LEVEL_IMG, EGL_CONTEXT_PRIORITY_HIGH_IMG, EGL_NONE};
            presenter = eglCreateContext(dpy, config, renderer, attrs);
            if (presenter) {
                EGLint level = 0;
                if (eglQueryContext(dpy, presenter, EGL_CONTEXT_PRIORITY_LEVEL_IMG, &level))
                    priority = level == EGL_CONTEXT_PRIORITY_HIGH_IMG;
                else eglGetError();
            } else eglGetError();
        }
        if (!presenter) presenter = eglCreateContext(dpy, config, renderer, version);
        if (presenter == EGL_NO_CONTEXT) return reject("shared GLES context");

        // Offscreen rendering uses only application FBOs. Prefer a pbuffer
        // for drivers that require a default framebuffer. If the window's
        // config is window-only, try a surfaceless binding instead.
        if (surfaces & EGL_PBUFFER_BIT) {
            const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            offscreen = eglCreatePbufferSurface(dpy, config, size);
            if (!offscreen) eglGetError();
        }
        if (!offscreen) {
            const char* ext = eglQueryString(dpy, EGL_EXTENSIONS);
            const char* version = eglQueryString(dpy, EGL_VERSION);
            if ((!version || !std::string_view(version).starts_with("1.5")) &&
                (!ext || std::string_view(ext).find("EGL_KHR_surfaceless_context") == std::string_view::npos))
                return reject("no offscreen surface");
        }
        if (!eglMakeCurrent(dpy, offscreen, offscreen, renderer))
            return reject("offscreen renderer");
        restored_window = false;

        // Validate sharing before handing the worker a game texture.
        GLuint probe = 0;
        GLint binding = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
        glGenTextures(1, &probe);
        glBindTexture(GL_TEXTURE_2D, probe);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
        glBindTexture(GL_TEXTURE_2D, binding);
        glFinish(); // Once per surface, outside the frame loop.
        quitting = ready = false;
        locked_clock = false;
        try {
            worker = std::thread(&TlsPresenter::run, this, probe);
        } catch (const std::system_error&) {
            glDeleteTextures(1, &probe);
            return reject("thread creation");
        }
        {
            std::unique_lock lock(mx);
            changed.wait(lock, [&]{ return ready; });
        }
        glDeleteTextures(1, &probe);
        if (failed()) {
            stop();
            return false;
        }
        tls_trace::cadence_sampling.store(transitions, std::memory_order_relaxed);
        return true;
    }

    bool adaptive() const { return follow; }
    bool gpu_pacing() const { return active() && overlap; }
    bool pair_would_overflow() {
        std::lock_guard lock(mx);
        return count + 2 > queue.size();
    }
    bool active() const { return worker.joinable(); }
    bool failed() const { return active() && fault.load() != nullptr; }
    bool restored() const { return restored_window; }
    bool synced() const { return locked_clock.load(); }
    const char* error() const {
        const auto reason = fault.load();
        return reason ? reason : "none";
    }

    bool stop() {
        if (active()) {
            {
                std::lock_guard lock(mx);
                quitting = true;
            }
            changed.notify_one();
            worker.join();
            tls_trace::cadence_sampling.store(false, std::memory_order_relaxed);
            // The worker has drained its own GL reads. Pending, unsubmitted
            // images were written by this context and need no reverse wait.
            for (unsigned i = 0; i < count; ++i)
                if (queue[i].written) glDeleteSync(queue[i].written);
            count = cursor = 0;
            for (auto& slot : slots) {
                if (slot.read) glDeleteSync(slot.read);
                slot = {};
            }
        }
        if (!restored_window) {
            restored_window = eglMakeCurrent(dpy, window, window, renderer);
            if (restored_window && !eglSwapInterval(dpy, 1)) eglGetError();
        }
        if (presenter) eglDestroyContext(dpy, std::exchange(presenter, EGL_NO_CONTEXT));
        if (offscreen) eglDestroySurface(dpy, std::exchange(offscreen, EGL_NO_SURFACE));
        return restored_window;
    }

    // Exactly one acquire/enqueue pair at a time on the producer. At most
    // three slots await display and one more might be in the worker.
    int acquire() {
        int index;
        GLsync read;
        {
            std::lock_guard lock(mx);
            do {
                index = cursor;
                cursor = (cursor + 1) % slots.size();
            } while (slots[index].busy);
            slots[index].busy = true;
            read = std::exchange(slots[index].read, nullptr);
        }
        wait_gpu(read);
        return index;
    }

    void enqueue(int index, GLuint tex, int w, int h, bool mid, bool wide = true, unsigned lines = 480,
                 const TlsTraceWork& work = {}) {
        Frame frame{index, tex, w, h, mid, wide, lines, fence(), Clock::now()};
        frame.cut = work.cut && !mid;
        const auto state = tls_trace::guest_state.load(std::memory_order_relaxed);
        const auto guest = state >> 32;
        frame.field = (guest & (tls_trace::FieldMode | tls_trace::Foreground | tls_trace::Cinematic)) ==
                      tls_trace::FieldMode;
        GLsync discarded = nullptr;
        {
            std::lock_guard lock(mx);
            if (count == queue.size()) {
                unsigned i = tls_evict(queue, follow && evicted);
                if (evicted) ++report.output.consecutive_skips;
                evicted = true;
                slots[queue[i].index].busy = false;
                discarded = queue[i].written;
                tls_trace::evict(queue[i].ticket.id, frame.enqueued);
                for (++i; i < count; ++i) queue[i - 1] = queue[i];
                --count;
                ++report.output.dropped;
            }
            frame.ticket = tls_trace::enqueue(work, frame.enqueued, count + 1, w, h, mid, follow, state);
            if (frame.ticket.mark) burst_pending = true;
            queue[count++] = frame;
            report.output.peak_queue = std::max(report.output.peak_queue, count);
        }
        changed.notify_one();
        if (discarded) glDeleteSync(discarded);
    }

    Report take() {
        std::lock_guard lock(mx);
        return std::exchange(report, Report{});
    }

private:
    struct Frame {
        int index;
        GLuint tex;
        int w, h;
        bool mid, wide;
        unsigned lines;
        GLsync written;
        Clock::time_point enqueued;
        tls_trace::Ticket ticket{};
        bool cut = false, field = false;
    };
    struct Slot { bool busy = false; GLsync read = nullptr; };
    EGLDisplay dpy = EGL_NO_DISPLAY;
    EGLSurface window = EGL_NO_SURFACE, offscreen = EGL_NO_SURFACE;
    EGLContext renderer = EGL_NO_CONTEXT, presenter = EGL_NO_CONTEXT;
    std::array<Slot, 8> slots{};
    std::array<Frame, 3> queue{};
    unsigned count = 0, cursor = 0;
    std::mutex mx;
    std::condition_variable changed;
    std::thread worker;
    std::atomic<const char*> fault{nullptr};
    std::atomic<bool> locked_clock{false};
    bool follow = true, evicted = false, burst_pending = false;
    bool overlap = false, priority = false, transitions = false, midpoint_pacing = false;
    bool protect_targets = false;
    bool ready = false, quitting = false, restored_window = true;
    Report report{};

    static bool supports_priority(const char* extensions) {
        std::string_view list = extensions ? extensions : "";
        while (!list.empty()) {
            auto end = list.find(' ');
            if (list.substr(0, end) == "EGL_IMG_context_priority") return true;
            if (end == list.npos) break;
            list.remove_prefix(end + 1);
        }
        return false;
    }

    bool reject(const char* reason) {
        fault = reason;
        eglGetError();
        stop();
        return false;
    }

    // Flush both directions so neither server-side wait can depend on
    // another call into the originating context. No CPU wait in normal use.
    static GLsync fence() {
        const auto sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (sync) glFlush();
        else glFinish();
        return sync;
    }
    static void wait_gpu(GLsync sync) {
        if (!sync) return;
        glWaitSync(sync, 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(sync);
    }

    bool blit(GLuint fbo, const Frame& item) {
        EGLint w = 0, h = 0;
        if (!item.tex || item.w <= 0 || item.h <= 0 ||
            !eglQuerySurface(dpy, window, EGL_WIDTH, &w) ||
            !eglQuerySurface(dpy, window, EGL_HEIGHT, &h) || w <= 0 || h <= 0)
            return false;
        const float aspect = item.wide ? 16.f / 9 : 4.f / 3;
        const float sh = std::min(float(h), w / aspect);
        const float sw = std::min(float(w), h * aspect);
        const float ph = sh * std::min(item.lines, 480u) / 480;
        const int x = std::lround((w - sw) / 2), y = std::lround((h - ph) / 2);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, item.tex, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glBlitFramebuffer(0, 0, item.w, item.h, x, y + int(std::lround(ph)), x + int(std::lround(sw)), y,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        return glGetError() == GL_NO_ERROR;
    }

    void run(GLuint probe) {
#ifdef __ANDROID__
        pthread_setname_np(pthread_self(), "TLS Present");
#endif
        TlsDisplayClock clock;
        TlsTraceScenes scenes;
        TlsDisplayStats scanout;
        TlsPresentationTime deadlines;
        TlsGapClock gaps;
        GLuint fbo = 0;
        const bool current = eglMakeCurrent(dpy, window, window, presenter);
        if (!current) {
            fault = "presentation window";
        } else if (!probe || !glIsTexture(probe)) {
            fault = "unshared textures";
        } else {
            if (!eglSwapInterval(dpy, 1)) eglGetError();
            glDisable(GL_DITHER);
            glClearColor(0, 0, 0, 1);
            glGenFramebuffers(1, &fbo);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, probe, 0);
            if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
                glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
                glGetError() != GL_NO_ERROR) fault = "presentation framebuffer";
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
            clock.init(dpy, window, Clock::now(), follow, !std::getenv("TLS_015_TIMING"), overlap, transitions, midpoint_pacing, protect_targets);
            deadlines.refresh();
            scanout.init(dpy, window);
            locked_clock = clock.synced();
            if (!fault && tls_trace::active()) {
                ++tls_trace::segment;
                if (tls_trace::visuals())
                    scenes.open(tls_trace::directory.c_str(), tls_trace::ring->header.session, tls_trace::rolling());
            }
        }
        {
            std::lock_guard lock(mx);
            ready = true;
        }
        changed.notify_one();

        using Ms = std::chrono::duration<double, std::milli>;
        double previous_swap = 0;
        unsigned steady_run = 0;
#ifdef TLS_DEVICE_WIIKIT
        unsigned resume_id = tls_play::resumes.load();
#endif
        while (!fault.load()) {
            const auto prepare = clock.prepare();
            Frame item;
            unsigned queued;
            bool burst;
            {
                std::unique_lock lock(mx);
                changed.wait(lock, [&] { return quitting || count; });
                // Leave the oldest item in the queue until due, so a
                // delayed midpoint remains eligible for replacement.
                if (!quitting && prepare > Clock::now())
                    changed.wait_until(lock, prepare, [&] { return quitting; });
                if (quitting) break;
                evicted = false;
                queued = count;
                item = queue[0];
                burst = std::exchange(burst_pending, false);
                for (unsigned i = 1; i < count; ++i) queue[i - 1] = queue[i];
                --count;
            }
            const auto start = Clock::now();
#ifdef TLS_DEVICE_WIIKIT
            if (auto current = tls_play::resumes.load(); current != resume_id) {
                resume_id = current;
                gaps = {};
                scanout.break_sequence();
                previous_swap = 0;
                steady_run = 0;
                clock = {};
                clock.init(dpy, window, start, follow, !std::getenv("TLS_015_TIMING"), overlap, transitions, midpoint_pacing, protect_targets);
                locked_clock = clock.synced();
                if (tls_trace::active()) ++tls_trace::segment;
            }
#endif
            clock.gameplay(item.field);
            const auto target = clock.begin(std::max(start, clock.due()), queued, item.cut, item.enqueued, item.mid);
            const bool used_steady = clock.steady();
            const auto due = clock.submission();
            TlsSwapInfo info;
            info.queued = queued;
            info.picture_id = item.ticket.id;
            tls_trace::update(info.picture_id, [&](auto& p) {
                p.begin = tls_trace::stamp(start);
                p.due = tls_trace::stamp(due);
                p.target = tls_trace::stamp(target);
                p.observed = tls_trace::cadence_data(clock.midpoint_lead(), clock.cadence_aligned(),
                    clock.cadence_shift(), used_steady && clock.guest_period() == tls_trace::Ns::zero());
                p.depth_out = queued;
                if (used_steady) p.fallback |= uint32_t(tls_trace::SteadyClock) << 24;
                if (protect_targets) p.activity |= tls_trace::ProtectTargets;
                if (clock.extended_target()) p.activity |= tls_trace::ExtendedTarget;
                if (midpoint_pacing) p.activity |= tls_trace::MidpointPacing;
                if (clock.midpoint_shifted()) p.activity |= tls_trace::MidpointShift;
                if (transitions) p.activity |= tls_trace::Transitions;
                if (clock.cut_adjusted()) p.activity |= tls_trace::CutAdjusted;
                if (clock.advanced_refresh()) p.activity |= tls_trace::NextRefresh;
                if (clock.pair_pacing()) p.flags |= tls_trace::PairPacing;
                if (clock.guarded()) p.flags |= tls_trace::Spaced;
                if (clock.rephased()) p.flags |= tls_trace::Recovered;
                p.period = clock.matched().count() ? clock.matched().count() : tls_vi::ntsc.count();
                p.anchor = tls_trace::stamp(clock.sampled_deadline());
                p.refresh = clock.sampled_interval().count();
                p.latency = clock.sampled_latency().count();
            });
            info.middle = item.mid;
            info.wait_ms = Ms(start - item.enqueued).count();
            if (due != Clock::time_point{} && start > due) info.wake_ms = Ms(start - due).count();
            info.prev_swap_ms = previous_swap;
            tls_vi::publish(clock.guest_period());
            locked_clock = clock.synced();
            // Classify delayed renderer writes separately from an
            // already-ready texture stuck waiting on the window GPU job.
            // One poll only in trace mode. Always retain the server wait.
            uint32_t gpu_status = priority ? tls_trace::HighPriority : 0u;
            if (item.written && info.picture_id) {
                const auto state = glClientWaitSync(item.written, 0, 0);
                if (state == GL_TIMEOUT_EXPIRED)
                    gpu_status |= tls_trace::FenceChecked | tls_trace::FencePending;
                else if (state == GL_ALREADY_SIGNALED || state == GL_CONDITION_SATISFIED)
                    gpu_status |= tls_trace::FenceChecked;
                else glGetError();
            }
            wait_gpu(item.written);
            const bool ok = blit(fbo, item);
            if (burst) scenes.burst(start);
            const bool sampled = ok && scenes.capture(item.w, item.h, info.picture_id, start, item.mid, item.wide);
            const auto read = fence();
            tls_trace::update(info.picture_id, [&](auto& p) {
                p.blit_end = tls_trace::stamp(Clock::now());
                p.flags |= gpu_status;
                if (sampled) p.flags |= tls_trace::Sample;
            });
            {
                std::lock_guard lock(mx);
                slots[item.index] = {false, read};
            }
            if (!ok) {
                fault = "window blit";
                break;
            }
            // Blit and flush up to 3 ms early. This leaves extra time for
            // the GPU and moves one picture out of the queue before a pair
            // arrives. Keep the original swap deadline and interrupt on stop.
            Clock::duration pacing_wait{};
            if (follow && Clock::now() < due) {
                const auto from = Clock::now();
                std::unique_lock lock(mx);
                if (changed.wait_until(lock, due, [&] { return quitting; })) break;
                pacing_wait = Clock::now() - from;
            }
            const bool scheduled = deadlines.submit(target);
            scanout.before_swap();
            const auto begin = Clock::now();
            const bool swapped = eglSwapBuffers(dpy, window);
            const auto end = Clock::now();
            info.swap_ms = previous_swap = Ms(end - begin).count();
            scanout.after_swap(swapped, info);
            tls_trace::update(info.picture_id, [&](auto& p) {
                p.swap_begin = tls_trace::stamp(begin);
                p.swap_end = tls_trace::stamp(end);
                p.flags |= swapped ? tls_trace::Swapped : tls_trace::Failed;
                if (scheduled) p.flags |= tls_trace::Scheduled;
            });
            if (!swapped) {
                fault = "window swap";
                break;
            }
            const auto d = scanout.take();
            // Preserve the single-interval rate sample when a poll returned
            // two completions. A valid long/short delivery is still a heartbeat.
            const auto delivered = d.interval_ns ? d.interval_ns : d.delivered_ns;
            if (delivered) {
                clock.observe(std::chrono::nanoseconds{delivered},
                              Clock::time_point{std::chrono::nanoseconds{d.interval_at}});
                tls_trace::update(info.picture_id, [&](auto& p) { p.observed |= delivered & tls_trace::interval_mask; });
            }
            std::lock_guard lock(mx);
            auto& s = report.output;
            ++s.frames;
            if (used_steady) ++s.steady_frames;
            if (clock.cadence_aligned()) ++s.aligned_frames;
            s.peak_cushion_us = std::max(s.peak_cushion_us, unsigned(clock.midpoint_lead().count() / 1000));
            steady_run = clock.steady() ? std::min(steady_run + 1, 24u) : 0;
            if (!steady_run) s.steady_hold = false;
            else if (steady_run >= 24 && d.max_gap_ms >= 32 && d.max_gap_ms <= 34 &&
                     d.gpu_lead_ms > 2 && d.latch_lead_ms > 2)
                s.steady_hold = true;
            if (item.mid) ++s.middle;
            if (scheduled) ++s.scheduled;
            gaps.observe(s, begin, end, true, true);
            report.present += end - start - pacing_wait;
            s.adaptive = follow;
            s.gpu_pacing = overlap;
            s.transitions = transitions;
            s.midpoint_pacing = midpoint_pacing;
            s.protect_targets = protect_targets;
            s.high_priority = priority;
            if (gpu_status & tls_trace::FenceChecked) ++s.fence_checks;
            if (gpu_status & tls_trace::FencePending) ++s.fence_pending;
            s.pair_pacing = clock.pair_pacing();
            if (clock.guarded()) ++s.spaced;
            if (clock.rephased()) ++s.recovered;
            if (pacing_wait.count()) ++s.prepared;
            s.matched_hz = clock.matched().count() ? 1e9 / clock.matched().count() : 0.;
            report.hz = clock.refresh_hz();
            auto& a = report.display;
            a.add_mid(d);
            a.intervals += d.intervals;
            a.short_intervals += d.short_intervals;
            a.late_intervals += d.late_intervals;
            a.gaps += d.gaps;
            a.unavailable += d.unavailable;
            a.error_ms += d.error_ms;
            if (d.max_gap_ms > a.max_gap_ms) {
                a.max_gap_ms = d.max_gap_ms;
                a.worst = d.worst;
                a.gpu_lead_ms = d.gpu_lead_ms;
                a.latch_lead_ms = d.latch_lead_ms;
            }
        }
        tls_vi::publish({}); // Fall back to the guest rate before releasing EGL.
        if (current) {
            scenes.close();
            if (fbo) glDeleteFramebuffers(1, &fbo);
            glFinish(); // Retire cross-context reads before giving SDL its window.
            eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }
        eglReleaseThread();
    }
};

#include "perf.h"
#include "gles.h"
#include <algorithm>
#include "arm64.h"
#include "rt.h"
#include "video.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#ifdef __ANDROID__
#include <SDL3/SDL.h>
#include <jni.h>
#endif

namespace {
std::atomic<bool> overlay{false}, native_trial{false};

// Once per reporting interval, independently of the number of guest threads.
// The process includes the render thread, audio, the JVM and driver workers.
uint64_t cpu_ns(clockid_t which) {
    timespec t{};
    if (clock_gettime(which, &t) != 0) return 0;
    return uint64_t(t.tv_sec) * 1000000000ull + uint64_t(t.tv_nsec);
}

#ifdef __ANDROID__
// Only on the renderer's once-per-second report path. Never enter Java
// while presenting a frame or holding the presenter's queue lock.
void prefer_steady_rate() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return;
    if (env->PushLocalFrame(4) < 0) {
        env->ExceptionClear();
        return;
    }
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    auto cls = activity ? env->GetObjectClass(activity) : nullptr;
    auto method = cls ? env->GetMethodID(cls, "preferSteadyRate", "()V") : nullptr;
    if (method) env->CallVoidMethod(activity, method);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        rt_log("perf: display hint unavailable");
    }
    env->PopLocalFrame(nullptr);
}
#endif

void update_overlay(double fps, double shown, const TlsOutputStats& output,
                    double render_ms, const char* stage, double stage_ms, const char* path) {
#ifdef __ANDROID__
    if (!overlay.load(std::memory_order_relaxed)) return;
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(6) < 0) return;
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (activity) {
        char line[144];
        if (native_trial.load(std::memory_order_relaxed))
            std::snprintf(line, sizeof line, "Test save · %.1f game · %.1f out · %gx · %.0f ms", fps, shown, output.scale, render_ms);
        else if (output.interpolate && output.scanout.gaps)
            std::snprintf(line, sizeof line, "%.1f out · %.1f game · %gx · Gap %.0f ms", shown, fps, output.scale, output.scanout.max_gap_ms);
        else if (output.interpolate)
            std::snprintf(line, sizeof line, "%.1f out · %.1f game · %gx · Render %.0f ms", shown, fps, output.scale, render_ms);
        else if (fps > 0 && stage_ms >= 1)
            std::snprintf(line, sizeof line, "%.1f FPS · %gx · Render %.0f ms · %s %.0f ms", fps, output.scale, render_ms, stage, stage_ms);
        else std::snprintf(line, sizeof line, "%.1f FPS · %gx · Render %.0f ms", fps, output.scale, render_ms);
        if (fps > 0 && path) {
            const size_t n = std::strlen(line);
            std::snprintf(line + n, sizeof line - n, "  ·  %s", path);
        }
        jclass cls = env->GetObjectClass(activity);
        auto method = cls ? env->GetMethodID(cls, "showPerf", "(Ljava/lang/String;)V") : nullptr;
        auto text = method ? env->NewStringUTF(line) : nullptr;
        if (text) env->CallVoidMethod(activity, method, text);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        overlay.store(false, std::memory_order_relaxed);
        rt_log("perf: HUD unavailable, continuing with log only");
    }
    env->PopLocalFrame(nullptr);
#else
    (void)fps; (void)shown; (void)output; (void)render_ms; (void)stage; (void)stage_ms; (void)path;
#endif
}
} // namespace

bool tls_trial_active() {
    return native_trial.load(std::memory_order_relaxed);
}

void tls_perf_overlay(bool enabled, bool trial) {
    native_trial.store(trial, std::memory_order_relaxed);
    overlay.store(enabled, std::memory_order_relaxed);
}

TlsFramePerf::TlsFramePerf()
    : idle(g_vperf.idle_all.load(std::memory_order_relaxed)),
      queued(g_vperf.wait_all.load(std::memory_order_relaxed)),
      app_cpu(cpu_ns(CLOCK_PROCESS_CPUTIME_ID)),
      render_cpu(cpu_ns(CLOCK_THREAD_CPUTIME_ID)) {}

void TlsFramePerf::report(double seconds, uint64_t frames, uint64_t total_draws, uint64_t total_links,
                          const TlsOutputStats& output, const TlsGpuQueue::Stats& gpu) {
    if (!(seconds > 0)) return;
    // Count XFB game frames, never swaps or refreshes of the same picture.
    // Empty intervals during startup / pauses have no per-frame denominator.
    auto delta = [](uint64_t& previous, uint64_t value) {
        const uint64_t diff = value >= previous ? value - previous : 0;
        previous = value;
        return diff;
    };
    const double fps = double(frames) / seconds;
    const double divisor = frames ? double(frames) : 1.0;
    const double wait_ms = delta(queued, g_vperf.wait_all.load(std::memory_order_relaxed)) / 1e6 / divisor;
    const double idle_ms = delta(idle, g_vperf.idle_all.load(std::memory_order_relaxed)) / 1e6 / divisor;
    const double app_pct = delta(app_cpu, cpu_ns(CLOCK_PROCESS_CPUTIME_ID)) / 1e7 / seconds;
    const double render_pct = delta(render_cpu, cpu_ns(CLOCK_THREAD_CPUTIME_ID)) / 1e7 / seconds;
    auto ms = [divisor](Duration value) { return std::chrono::duration<double, std::milli>(value).count() / divisor; };
    const double render_ms = ms(render);
    rt_log("perf: %.1f fps (%llu in %.2fs) links %llu | %s: draws %.0f render %.1f present %.1f readback %.1f queue %.1f idle %.1f ms | CPU app %.0f%% render %.0f%% | ARM64 blocks %llu",
           fps, (unsigned long long)frames, seconds, (unsigned long long)delta(links, total_links),
           frames ? "per frame" : "interval", delta(draws, total_draws) / divisor, render_ms,
           ms(present), ms(readback), wait_ms, idle_ms, app_pct, render_pct, (unsigned long long)tls_arm64_blocks());
    render = present = readback = Duration::zero();
    const auto batch = tls_gles_draw_stats();
    const auto pieces_per_frame = delta(pieces, batch.pieces) / divisor;
    const auto issued = delta(calls, batch.calls);
    const auto calls_per_frame = issued / divisor;
    const auto estimated = delta(legacy, batch.legacyCalls);
    const auto restarted = delta(restartGroups, batch.restartGroups);
    const auto individual = delta(fallback, batch.fallbackCalls);
    if (estimated)
        rt_log("perf: multi-piece | legacy %llu actual %llu restart groups %llu individual %llu",
               (unsigned long long)estimated, (unsigned long long)issued,
               (unsigned long long)restarted, (unsigned long long)individual);
    constexpr const char* labels[] = {"Shaders", "State", "Uniforms", "Textures", "Vertices", "Draw", "Copy", "Upload"};
    static_assert(sizeof labels / sizeof *labels == std::tuple_size_v<decltype(steps)>);
    const auto peak = std::max_element(steps.begin(), steps.end()) - steps.begin();
    auto part = [&](size_t i) { return steps[i] / 1e6 / divisor; };
    if (steps[peak] || pieces_per_frame)
        rt_log("perf: renderer %s ms | shaders %.1f state %.1f uniforms %.1f textures %.1f vertices %.1f draw %.1f copy %.1f upload %.1f | batches %.0f pieces in %.0f calls",
               frames ? "per frame" : "interval", part(0), part(1), part(2), part(3), part(4), part(5), part(6), part(7),
               pieces_per_frame, calls_per_frame);
    // The stream timings are nested in Uniforms and Vertices. Keep them
    // separate from the stage totals. Only completed uploads count here.
    const auto streams = tls_gles_take_stream_stats();
    if (streams.unpack_calls || streams.unpack_busy)
        rt_log("perf: texture stream | %.2f MiB in %llu transfers | busy fallback %llu",
               streams.unpack_bytes / 1048576.0, (unsigned long long)streams.unpack_calls,
               (unsigned long long)streams.unpack_busy);
    const char* path = streams.direct ? (streams.mapped || streams.staged ? "Mixed" : "Direct") :
                       streams.mapped ? "Range" : streams.staged ? "Staged" : nullptr;
    if (path)
        rt_log("perf: streams %s | writes per %s direct %.0f range %.0f staged %.0f | %.2f MiB transfer %.2f ms | uniform binds %.0f in %.2f ms",
               path, frames ? "frame" : "interval", streams.direct / divisor, streams.mapped / divisor,
               streams.staged / divisor, streams.bytes / 1048576.0 / divisor, streams.upload_ns / 1e6 / divisor,
               streams.binds / divisor, streams.bind_ns / 1e6 / divisor);
    const double shown = double(output.frames) / seconds;
    rt_log("perf: output %.1f fps | middle %.1f fps | drops %llu behind %llu cuts %llu | GPU pending %llu of %llu peak %llu errors %llu",
           shown, double(output.middle) / seconds, (unsigned long long)output.dropped,
           (unsigned long long)output.behind, (unsigned long long)output.cuts,
           (unsigned long long)gpu.late, (unsigned long long)gpu.polls,
           (unsigned long long)gpu.peak, (unsigned long long)gpu.failures);
    rt_log("perf: timing | gaps %llu over %u ms worst %.1f ms | swap max %.1f ms | shader max %.1f ms | learned %llu fallback draws %llu",
           (unsigned long long)output.gaps, TlsGapClock::threshold(output.interpolate), output.max_gap_ms,
           output.max_swap_ms, output.shader_ns / 1e6,
           (unsigned long long)output.learned, (unsigned long long)output.fallback);
    rt_log("perf: cadence | intervals %llu short %llu late %llu | mean error %.2f ms | peak queue %u | target %.2f ms | scheduled %llu",
           (unsigned long long)output.intervals, (unsigned long long)output.short_intervals,
           (unsigned long long)output.late_intervals, output.intervals ? output.error_ms / output.intervals : 0.,
           output.peak_queue, TlsGapClock::period_ms(output.interpolate), (unsigned long long)output.scheduled);
    if (output.interpolate) {
        const auto& d = output.scanout;
        rt_log("perf: display | intervals %llu short %llu late %llu | gaps %llu worst %.2f ms mean error %.2f ms | unavailable %llu | refresh %.2f Hz | thread drops %llu",
               (unsigned long long)d.intervals, (unsigned long long)d.short_intervals,
               (unsigned long long)d.late_intervals, (unsigned long long)d.gaps, d.max_gap_ms,
               d.intervals ? d.error_ms / d.intervals : 0., (unsigned long long)d.unavailable,
               output.refresh_hz, (unsigned long long)output.thread_drops);
        if (d.gaps && d.worst.queued) {
            const auto& i = d.worst;
            rt_log("perf: hitch | gap %.2f ms %s queue %u age %.2f ms late %.2f ms swap %.2f ms prior %.2f ms GPU lead %.2f ms latch lead %.2f ms",
                   d.max_gap_ms, i.middle ? "middle" : "real", i.queued, i.wait_ms, i.wake_ms,
                   i.swap_ms, i.prev_swap_ms, d.gpu_lead_ms, d.latch_lead_ms);
        }
        if (output.adaptive)
            rt_log("perf: pairs | mode %s | spaced %llu recovered %llu | middle timestamps %llu valid %llu invalid run %llu",
                   output.protect_targets ? "0.21" : output.midpoint_pacing ? "0.19" : output.transitions ? "0.18" : output.gpu_pacing ? "0.17" : output.pair_pacing ? "0.16" : "0.15",
                   (unsigned long long)output.spaced, (unsigned long long)output.recovered,
                   (unsigned long long)d.valid_mid, (unsigned long long)d.invalid_mid,
                   (unsigned long long)d.longest_invalid_mid);
        if (output.adaptive)
            rt_log("perf: overlap | priority %s | early %llu pressure %llu | pending at dequeue %llu of %llu",
                   output.high_priority ? "high" : "default",
                   (unsigned long long)output.early_flushes, (unsigned long long)output.pressure_skips,
                   (unsigned long long)output.fence_pending, (unsigned long long)output.fence_checks);
        if (output.adaptive)
            rt_log("perf: sync | matched %.3f Hz | prepared %llu | consecutive skips %llu",
                   output.matched_hz, (unsigned long long)output.prepared,
                   (unsigned long long)output.consecutive_skips);
    }
    if (output.steady_frames) {
        rt_log("perf: steady %llu pictures", (unsigned long long)output.steady_frames);
        rt_log("perf: aligned %llu pictures lead %u us",
               (unsigned long long)output.aligned_frames, output.peak_cushion_us);
#ifdef __ANDROID__
        if (!rate_requested && output.midpoint_pacing && output.steady_hold && !output.gaps && !output.cuts &&
            !output.thread_drops && !output.behind) {
            rate_requested = true;
            prefer_steady_rate();
        }
#endif
    }
    update_overlay(fps, shown, output, render_ms, labels[peak], part(peak), path);
    steps.fill(0);
}

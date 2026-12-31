#pragma once
#include "gameplay_trace.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <cstdint>
#include <initializer_list>
#include <string_view>

struct TlsSwapInfo {
    double wait_ms = 0, wake_ms = 0, swap_ms = 0, prev_swap_ms = 0;
    unsigned queued = 0;
    bool middle = false;
    uint64_t picture_id = 0;
};

struct TlsDisplaySample {
    uint64_t intervals = 0, short_intervals = 0, late_intervals = 0;
    uint64_t gaps = 0, unavailable = 0;
    uint64_t valid_mid = 0, invalid_mid = 0, longest_invalid_mid = 0;
    void add_mid(const TlsDisplaySample& other) {
        valid_mid += other.valid_mid;
        invalid_mid += other.invalid_mid;
        if (other.longest_invalid_mid > longest_invalid_mid) longest_invalid_mid = other.longest_invalid_mid;
    }
    double error_ms = 0, max_gap_ms = 0;
    TlsSwapInfo worst{};
    double gpu_lead_ms = -1, latch_lead_ms = -1;
    int64_t interval_at = 0; // CLOCK_MONOTONIC time of the last single in a catch-up poll.
    int64_t delivered_ns = 0; // Actual interval, including uneven pairs.
    int64_t interval_ns = 0; // Most recent single ~60 Hz interval, independent of worst.
};

// Presenter thread only. This measures actual scan-out of the 60 Hz stream,
// independently of the requested presentation times and swap return times.
class TlsDisplayStats {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    PFNEGLGETNEXTFRAMEIDANDROIDPROC next_id = nullptr;
    PFNEGLGETFRAMETIMESTAMPSANDROIDPROC query = nullptr;
    EGLint events[3]{EGL_DISPLAY_PRESENT_TIME_ANDROID};
    EGLint event_count = 1;
    static constexpr unsigned delay = 4, capacity = 8;
    struct Pending {
        EGLuint64KHR id = 0;
        TlsSwapInfo info{};
    };
    Pending pending[capacity]{};
    unsigned head = 0, count = 0;
    EGLnsecsANDROID last = 0;
    uint64_t invalid_run = 0;
    TlsDisplaySample sample{};

    static bool supported(std::string_view extensions) {
        while (!extensions.empty()) {
            const auto end = extensions.find(' ');
            if (extensions.substr(0, end) == "EGL_ANDROID_get_frame_timestamps") return true;
            if (end == extensions.npos) break;
            extensions.remove_prefix(end + 1);
        }
        return false;
    }

    void observe(const EGLnsecsANDROID* times) {
        const auto time = times[0];
        if (pending[head].info.picture_id) {
            int64_t gpu = 0, latch = 0;
            for (EGLint i = 1; i < event_count; ++i) {
                if (events[i] == EGL_RENDERING_COMPLETE_TIME_ANDROID) gpu = times[i];
                else latch = times[i];
            }
            tls_trace::displayed(pending[head].info.picture_id, pending[head].id, time, gpu, latch,
                                 time == EGL_TIMESTAMP_INVALID_ANDROID);
        }
        // INVALID means the event never occurred. Keep the last scan-out
        // so a dropped picture's extra time on screen is still measured.
        if (time == EGL_TIMESTAMP_INVALID_ANDROID) {
            if (pending[head].info.middle) {
                ++sample.invalid_mid;
                ++invalid_run;
                if (invalid_run > sample.longest_invalid_mid) sample.longest_invalid_mid = invalid_run;
            }
            ++sample.unavailable;
            return;
        }
        if (time <= last) {
            invalid_run = 0;
            ++sample.unavailable;
            last = 0;
            return;
        }
        if (pending[head].info.middle) {
            ++sample.valid_mid;
            invalid_run = 0;
        }
        if (last) {
            const auto ns = time - last;
            const double ms = ns / 1e6;
            constexpr double target = 16.683333;
            if (ms > 500) { // Discontinuity, e.g. a suspended window.
                ++sample.unavailable;
            } else {
                ++sample.intervals;
                sample.delivered_ns = ns;
                if (ms < target * .75) ++sample.short_intervals;
                if (ms > target * 1.25) ++sample.late_intervals;
                if (ms > 25) ++sample.gaps;
                if (ns >= 16'300'000 && ns <= 17'000'000) {
                    sample.interval_ns = ns;
                    sample.interval_at = time;
                }
                if (ms > sample.max_gap_ms) {
                    sample.max_gap_ms = ms;
                    sample.worst = pending[head].info;
                    sample.gpu_lead_ms = sample.latch_lead_ms = -1;
                    // Never wait for secondary timestamps. Discard pending,
                    // invalid or inconsistent events for this picture only.
                    for (EGLint i = 1; i < event_count; ++i) {
                        if (times[i] <= 0 || times[i] > time) continue;
                        const double lead = (time - times[i]) / 1e6;
                        if (events[i] == EGL_RENDERING_COMPLETE_TIME_ANDROID) sample.gpu_lead_ms = lead;
                        else sample.latch_lead_ms = lead;
                    }
                }
                sample.error_ms += ms > target ? ms - target : target - ms;
            }
        }
        last = time;
    }

public:
    // Pending pre-pause timestamps must not turn a deliberate pause
    // into a seconds-long scan-out hitch in the next performance report.
    void break_sequence() {
        head = count = invalid_run = 0;
        last = 0;
    }
    void init(EGLDisplay d, EGLSurface s) {
        *this = {};
        if (d == EGL_NO_DISPLAY || s == EGL_NO_SURFACE) return;
        const char* extensions = eglQueryString(d, EGL_EXTENSIONS);
        if (!extensions) {
            eglGetError();
            return;
        }
        if (!supported(extensions)) return;
        auto supports = reinterpret_cast<PFNEGLGETFRAMETIMESTAMPSUPPORTEDANDROIDPROC>(
            eglGetProcAddress("eglGetFrameTimestampSupportedANDROID"));
        auto get_id = reinterpret_cast<PFNEGLGETNEXTFRAMEIDANDROIDPROC>(
            eglGetProcAddress("eglGetNextFrameIdANDROID"));
        query = reinterpret_cast<PFNEGLGETFRAMETIMESTAMPSANDROIDPROC>(
            eglGetProcAddress("eglGetFrameTimestampsANDROID"));
        if (!supports || !get_id || !query) return;
        if (!supports(d, s, events[0]) || !eglSurfaceAttrib(d, s, EGL_TIMESTAMPS_ANDROID, EGL_TRUE)) {
            eglGetError();
            return;
        }
        // A single EGL query returns all supported times for the same ID.
        for (EGLint event : {EGL_RENDERING_COMPLETE_TIME_ANDROID, EGL_COMPOSITION_LATCH_TIME_ANDROID}) {
            if (supports(d, s, event)) events[event_count++] = event;
            else eglGetError();
        }
        display = d;
        surface = s;
        next_id = get_id;
    }

    bool available() const { return next_id != nullptr; }

    void before_swap() {
        if (next_id && !next_id(display, surface, &pending[(head + count) % capacity].id)) {
            eglGetError();
            ++sample.unavailable;
            next_id = nullptr; // Retry on the next window.
        }
    }

    void after_swap(bool success, TlsSwapInfo info = {}) {
        if (!success || !available()) return;
        pending[(head + count) % capacity].info = info;
        ++count; // Commit the ID only after its swap succeeds.
        // Give the compositor four subsequent swaps to report a timestamp.
        // Query in submission order. Never wait, retry only on a later swap,
        // and allow one extra query per swap to catch up after a pending ID.
        for (unsigned i = 0; i < 2 && count > delay; ++i) {
            EGLnsecsANDROID times[3]{};
            if (!query(display, surface, pending[head].id, event_count, events, times)) {
                const auto error = eglGetError();
                // A driver may advertise individual events then reject the
                // combined list. Retry present-only on a later swap.
                const bool downgrade = event_count > 1 &&
                    (error == EGL_BAD_PARAMETER || error == EGL_BAD_ATTRIBUTE || error == EGL_BAD_MATCH);
                if (downgrade) {
                    event_count = 1;
                    if (count < capacity) break;
                }
                ++sample.unavailable;
                tls_trace::displayed(pending[head].info.picture_id, pending[head].id, 0, 0, 0);
                invalid_run = 0;
                last = 0; // Unknown history. Avoid manufacturing a long gap.
                if (error != EGL_BAD_ACCESS && !downgrade) {
                    next_id = nullptr;
                    return;
                }
            } else if (times[0] == EGL_TIMESTAMP_PENDING_ANDROID) {
                if (count < capacity) break;
                ++sample.unavailable;
                tls_trace::displayed(pending[head].info.picture_id, pending[head].id, 0, 0, 0);
                invalid_run = 0;
                last = 0;
            } else {
                observe(times);
            }
            head = (head + 1) % capacity;
            --count;
        }
    }

    TlsDisplaySample take() {
        const auto result = sample;
        sample = {};
        return result;
    }
};

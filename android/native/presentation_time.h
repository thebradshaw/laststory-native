#pragma once
#include <chrono>
#include <string_view>
#include <EGL/egl.h>
#include <EGL/eglext.h>

// Called by the current window owner. The deadline is a request to the compositor. The
// CPU timer remains in charge of submission, including on unsupported EGLs.
class TlsPresentationTime {
    using Clock = std::chrono::steady_clock;
    PFNEGLPRESENTATIONTIMEANDROIDPROC set = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;

    static bool supported(const char* extensions) {
        std::string_view list = extensions ? extensions : "";
        while (!list.empty()) {
            auto end = list.find(' ');
            if (list.substr(0, end) == "EGL_ANDROID_presentation_time") return true;
            if (end == list.npos) break;
            list.remove_prefix(end + 1);
        }
        return false;
    }
public:
    void refresh() {
        set = nullptr;
        display = eglGetCurrentDisplay();
        if (display != EGL_NO_DISPLAY && supported(eglQueryString(display, EGL_EXTENSIONS)))
            set = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(
                eglGetProcAddress("eglPresentationTimeANDROID"));
    }
    bool available() const { return set != nullptr; }
    bool submit(Clock::time_point target) {
        if (!set) return false;
        const auto surface = eglGetCurrentSurface(EGL_DRAW);
        if (surface == EGL_NO_SURFACE) return false;
        // Android libc++ steady_clock uses CLOCK_MONOTONIC, the EGL timebase.
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            target.time_since_epoch()).count();
        if (set(display, surface, ns) == EGL_TRUE) return true;
        eglGetError(); // Leave no stale extension error for SDL's next swap.
        set = nullptr; // Retry only after surface resume.
        return false;
    }
};

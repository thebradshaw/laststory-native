// Mock extension discovery, surface replacement and failure, with no driver.
#include "presentation_time.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace std::chrono_literals;

static const char* extensions = nullptr;
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLSurface surface = EGL_NO_SURFACE;
static bool proc = false, fail = false;
static int calls = 0, errors = 0;
static EGLnsecsANDROID last = -1;
static EGLBoolean EGLAPIENTRY request(EGLDisplay d, EGLSurface s, EGLnsecsANDROID ns) {
    assert(d == display && s == surface && s != EGL_NO_SURFACE);
    ++calls;
    last = ns;
    return fail ? EGL_FALSE : EGL_TRUE;
}
extern "C" {
EGLDisplay eglGetCurrentDisplay() { return display; }
EGLSurface eglGetCurrentSurface(EGLint which) { assert(which == EGL_DRAW); return surface; }
EGLint eglGetError() { ++errors; return EGL_BAD_SURFACE; }
const char* eglQueryString(EGLDisplay d, EGLint what) {
    assert(d == display && d != EGL_NO_DISPLAY && what == EGL_EXTENSIONS);
    return extensions;
}
__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char* name) {
    assert(!std::strcmp(name, "eglPresentationTimeANDROID"));
    return proc ? reinterpret_cast<__eglMustCastToProperFunctionPointerType>(request) : nullptr;
}
}
int main() {
    TlsPresentationTime egl;
    auto target = std::chrono::steady_clock::time_point{} + 7300s + 16833333ns;
    egl.refresh();
    assert(!egl.available() && !egl.submit(target));
    display = reinterpret_cast<EGLDisplay>(1);
    egl.refresh();
    assert(!egl.available());
    proc = true;
    extensions = "EGL_ANDROID_presentation_time2 EGL_XEGL_ANDROID_presentation_time";
    egl.refresh();
    assert(!egl.available());
    proc = false;
    extensions = "EGL_A  EGL_ANDROID_presentation_time EGL_B";
    egl.refresh();
    assert(!egl.available());
    proc = true;
    egl.refresh();
    assert(egl.available() && !egl.submit(target) && !calls);
    surface = reinterpret_cast<EGLSurface>(2);
    assert(egl.submit(target) && last == 7300016833333LL && calls == 1);
    surface = reinterpret_cast<EGLSurface>(3);
    fail = true;
    assert(!egl.submit(target) && !egl.submit(target) && calls == 2 && errors == 1);
    fail = false;
    egl.refresh();
    assert(egl.submit(target) && calls == 3);
    std::puts("PASS   EGL timestamps, capability fallback, new surface and resume");
}

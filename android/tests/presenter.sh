#!/bin/sh
# Linux, Mesa EGL/GLES 3.2 development files, and a linker supporting --wrap.
# No game files, SDL, Android build or display server needed.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -pthread -Inative tests/presenter.cpp \
    -Wl,--wrap=eglSwapBuffers,--wrap=eglQueryString,--wrap=eglQueryContext,--wrap=eglCreateContext,--wrap=eglMakeCurrent,--wrap=eglCreatePbufferSurface \
    -Wl,--wrap=glFenceSync,--wrap=glDeleteSync \
    -lEGL -lGLESv2 -o "$out/check"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
unset TLS_FIXED_PRESENTER TLS_016_GPU TLS_015_TIMING
timeout 30s "$out/check"
TLS_FIXED_PRESENTER=1 timeout 30s "$out/check"

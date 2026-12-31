#!/bin/sh
# Mesa offscreen GLES 3.2, Linux and a linker supporting --wrap.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -Inative tests/trace_scenes.cpp \
    -Wl,--wrap=glClientWaitSync,--wrap=glReadPixels,--wrap=glMapBufferRange,--wrap=glFinish \
    -lEGL -lGLESv2 -o "$out/check"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
timeout 30s "$out/check" "$out"

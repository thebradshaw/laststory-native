#!/bin/sh
# GLES 3.2 host test. Interpose only extension detection and draw counters.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -DTLS_PORTABLE=1 -Inative \
    tests/restart.cpp native/gles.cpp \
    -Wl,--wrap=glGetStringi,--wrap=glDrawArrays,--wrap=glDrawElementsBaseVertex,--wrap=glClientWaitSync \
    -lEGL -lGLESv2 -o "$out/check"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
"$out/check"

#!/bin/sh
# Linux host with Mesa ES 3.2, EXT_buffer_storage and a linker with --wrap.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -DTLS_PORTABLE -Inative tests/gles_stream.cpp native/gles.cpp \
    -Wl,--wrap=glGetBufferParameteriv,--wrap=glMapBufferRange,--wrap=glUnmapBuffer,--wrap=glBufferSubData,--wrap=eglGetProcAddress,--wrap=glClientWaitSync,--wrap=glTexSubImage2D \
    -lEGL -lGLESv2 -o "$out/check"
export EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
for test in query storage missing persistent range disabled large loss unpack probe; do
    "$out/check" "$test"
done

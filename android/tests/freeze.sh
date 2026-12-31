#!/bin/sh
# Requires the staged runtime and the host SDL3 build. Optional first argument
# selects an alternate directory containing the patched runtime .cpp files.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
rt=build/android/stage/wiikit/runtime
sdl=build/android/SDL3-3.2.24/include
lib="$PWD/build/android/host-portable/lib"
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -pthread -DTLS_PORTABLE=1 -DTLS_PROBE=1 -DTLS_DEVICE_WIIKIT=1 \
    -I"${1:-$rt}" -I"$rt" -Iandroid/native -I"$sdl" android/tests/freeze.cpp \
    -L"$lib" -Wl,-rpath,"$lib" -lSDL3 -o "$out/check"
SDL_AUDIO_DRIVER=dummy WIIKIT_AUDIO_MS=100 timeout 10s "$out/check"

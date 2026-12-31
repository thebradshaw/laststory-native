#!/usr/bin/env bash
# Run after python3 android/build.py --portable --host-test
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
host=${TLS_TEST_HOST:-$PWD/build/android/host-portable}
rt=${TLS_TEST_RUNTIME:-build/android/stage/wiikit/runtime}
sdl=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$host/CMakeCache.txt")
"${CXX:-c++}" -std=gnu++20 -UNDEBUG -DTLS_DEVICE_WIIKIT=1 -I"$rt" -Iandroid/native \
    -I"$host/sdl/include-revision" -I"$sdl/include" android/tests/audio_output.cpp \
    -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -pthread -o "$out/check"
unset WIIKIT_AUDIO_MS WIIKIT_AUDIODUMP SDL_AUDIO_DEVICE_SAMPLE_FRAMES SDL_ANDROID_LOW_LATENCY_AUDIO
for mode in 0 1 2; do "$out/check" "$mode"; done

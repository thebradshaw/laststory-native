#!/usr/bin/env bash
# Run after python3 android/build.py --portable --host-test on Linux with Mesa.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
host=${TLS_TEST_HOST:-$PWD/build/android/host-portable}
rt=${TLS_TEST_RUNTIME:-build/android/stage/wiikit/runtime}
if [[ ! -f $host/runtime/librecomp.a || ! -f $rt/video.cpp ]]; then
    echo "Run python3 android/build.py --portable --host-test first" >&2
    exit 1
fi
sdl=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$host/CMakeCache.txt")
# Reuse the host runtime and SDL. Replace only main and the video translation unit.
mapfile -d '' objects < <(find "$host/runtime/CMakeFiles/"{wiikit_core,wiikit_hw,wiiboot}.dir \
    -name '*.cpp.o' ! -name video.cpp.o ! -name entry.cpp.o -print0)
"${CXX:-c++}" -std=gnu++20 -UNDEBUG -ffp-contract=off -DTLS_PORTABLE=1 -DTLS_PROBE=1 \
    -I"$rt" -Iandroid/native -I"$host/sdl/include-revision" -I"$sdl/include" \
    -DTLS_DEVICE_WIIKIT=1 android/tests/play_pause.cpp "${objects[@]}" "$host/runtime/librecomp.a" \
    -lGLESv2 -lEGL -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -o "$out/check"
export SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
export WIIKIT_OLD_PRESENT=1
cp config/keys-confirm-a.txt "$out/keys.txt"
cd "$out"
timeout 16s "$out/check"

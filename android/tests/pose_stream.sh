#!/usr/bin/env bash
# Use the same staged objects as interpolation.sh, replacing the FIFO parser.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
host=${TLS_TEST_HOST:-$PWD/build/android/host-portable}
rt=${TLS_TEST_RUNTIME:-build/android/stage/wiikit/runtime}
sdl=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$host/CMakeCache.txt")
mapfile -d '' objects < <(find "$host/runtime/CMakeFiles/"{wiikit_core,wiikit_hw,wiiboot}.dir \
    -name '*.cpp.o' ! -name gx.cpp.o ! -name entry.cpp.o -print0)
"${CXX:-c++}" -std=gnu++20 -UNDEBUG -ffp-contract=off -DTLS_PORTABLE=1 -DTLS_PROBE=1 \
    -I"$rt" -Iandroid/native -I"$host/sdl/include-revision" -I"$sdl/include" \
    android/tests/pose_stream.cpp "${objects[@]}" "$host/runtime/librecomp.a" \
    -lGLESv2 -lEGL -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -o "$out/check"
"$out/check"

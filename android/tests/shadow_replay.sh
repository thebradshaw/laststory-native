#!/usr/bin/env bash
# Build a CPU-only shadow replay executable with the same renderer as the APK.
# Stage the host runtime with python3 android/build.py --portable --host-test.
set -euo pipefail
if [[ $# != 1 && ( $# != 2 || ${2:-} != --anchor-trial ) ]]; then
    echo "Usage: $0 output-executable [--anchor-trial]" >&2
    exit 2
fi
out="$(realpath -m -- "$1")"
cd "$(dirname "$0")/../.."
host=${TLS_TEST_HOST:-$PWD/build/android/host-portable}
rt=${TLS_TEST_RUNTIME:-$PWD/build/android/stage/wiikit/runtime}
if [[ ! -f $host/runtime/librecomp.a || ! -f $rt/video.cpp ]]; then
    echo "Run python3 android/build.py --portable --host-test first" >&2
    exit 1
fi
extra=()
if [[ ${2:-} == --anchor-trial ]]; then
    tmp=$(mktemp -d)
    trap 'rm -rf "$tmp"' EXIT
    cp android/native/shadow.inc "$tmp/"
    patch --batch -s -d "$tmp" -p1 < android/tests/anchor_trial.diff
    extra=(-I"$tmp")
fi
sdl=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$host/CMakeCache.txt")
mapfile -d '' objects < <(find "$host/runtime/CMakeFiles/"{wiikit_core,wiikit_hw,wiiboot}.dir \
    -name '*.cpp.o' ! -name video.cpp.o ! -name entry.cpp.o -print0)
"${CXX:-c++}" -std=gnu++20 -UNDEBUG -ffp-contract=off -DTLS_PORTABLE=1 -DTLS_PROBE=1 \
    "${extra[@]}" -I"$rt" -Iandroid/native -I"$host/sdl/include-revision" -I"$sdl/include" \
    android/tools/shadow_replay.cpp "${objects[@]}" "$host/runtime/librecomp.a" \
    -lGLESv2 -lEGL -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -o "$out"

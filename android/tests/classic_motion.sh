#!/usr/bin/env bash
# Compare position decisions with a separately staged 0.23 source tree.
set -euo pipefail
old=$(realpath "${1:?Supply the path to the staged Android 0.23 tree}")
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
host=${TLS_TEST_HOST:-$PWD/build/android/host-portable}
for tree in "$old" "$PWD"; do
    test -f "$tree/build/android/stage/wiikit/runtime/video.cpp" || {
        echo "Stage the runtime in $tree before running this test" >&2
        exit 1
    }
done
sdl=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$host/CMakeCache.txt")
mapfile -d '' objects < <(find "$host/runtime/CMakeFiles/"{wiikit_core,wiikit_hw,wiiboot}.dir \
    -name '*.cpp.o' ! -name video.cpp.o ! -name entry.cpp.o -print0)
build_ref() {
    local v="$1" src="$2" rt="$2/build/android/stage/wiikit/runtime"
    "${CXX:-c++}" -std=gnu++20 -UNDEBUG -ffp-contract=off -DTLS_PORTABLE=1 -DTLS_PROBE=1 -DTEST_BUILD="$v" \
        -I"$rt" -I"$src/android/native" -I"$host/sdl/include-revision" -I"$sdl/include" \
        android/tests/classic_motion.cpp "${objects[@]}" "$host/runtime/librecomp.a" \
        -lGLESv2 -lEGL -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -o "$out/check$v"
    "$out/check$v" > "$out/$v.txt"
    sha256sum "$out/$v.txt"
    wc -l "$out/$v.txt"
}
build_ref 23 "$old"
build_ref 35 "$PWD"
cmp "$out/23.txt" "$out/35.txt"
echo 'PASS 0.23 and 0.41 classic have identical matrix words and acceptance masks.'

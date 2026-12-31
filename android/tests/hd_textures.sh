#!/bin/sh
# Optional first argument selects an alternate patched runtime.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
rt=build/android/stage/wiikit/runtime
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -pthread -DTLS_PORTABLE=1 \
    -I"${1:-$rt}" -I"$rt" -Iandroid/native android/tests/hd_textures.cpp -o "$out/check"
timeout 15s "$out/check" "$out"

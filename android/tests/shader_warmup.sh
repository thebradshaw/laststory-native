#!/usr/bin/env bash
# After python3 android/build.py --portable --host-test, with EGL and Mesa ES.
set -euo pipefail
cd "$(dirname "$0")/../.."
rt=${TLS_TEST_RUNTIME:-build/android/stage/wiikit/runtime}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -UNDEBUG -Iandroid/native -I"$rt" \
  android/tests/shader_warmup.cpp "$rt/gxshader.cpp" android/native/shaders.cpp \
  -lEGL -lGLESv2 -o "$out/check"
EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 "$out/check"

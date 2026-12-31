#!/bin/sh
# Run after staging WiiKit. Requires Mesa EGL and GLESv2 development files.
set -eu
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -DTLS_PORTABLE=1 \
    -Ibuild/android/stage/wiikit/runtime -Iandroid/native \
    android/tests/hd_upload.cpp android/native/gles.cpp -lEGL -lGLESv2 -o "$out/check"
export EGL_PLATFORM=surfaceless
"$out/check"
"$out/check" stream

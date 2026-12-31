#!/usr/bin/env bash
# Standalone host test. No Android SDK, disc, or GLES context required.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -Wall -Wextra -O2 -UNDEBUG -Iandroid/native \
    android/tests/motion_log.cpp -o "$out/check"
"$out/check" "$out"

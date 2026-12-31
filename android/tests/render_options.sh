#!/usr/bin/env bash
# After staging WiiKit, test launch flags, queue sampling, save isolation and timing.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for test in graphics gpu_queue trial_save frame_pacing gaps presentation_time display_clock display_stats draw_index model_motion; do
    "${CXX:-c++}" -std=c++20 -UNDEBUG -Iandroid/native "android/tests/$test.cpp" -o "$out/$test"
    "$out/$test" "$out"
done

# This check requires the runtime headers staged by android/build.py.
rt=build/android/stage/wiikit/runtime
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -Iandroid/native -I"$rt" \
    android/tests/game_language.cpp "$rt/sysconf.cpp" -o "$out/game_language"
"$out/game_language" "$out"
"${CXX:-c++}" -std=c++20 -O3 -UNDEBUG -ffp-contract=off -Iandroid/native -I"$rt" \
    android/tests/draw_match.cpp -o "$out/draw_match"
"$out/draw_match"
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$rt" -Iandroid/native -DTLS_STATIC_GAME android/tests/game_timing.cpp "$rt/mem.cpp" -o "$out/timing"
"$out/timing"

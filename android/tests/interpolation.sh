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
pause_flags=()
if [[ -n ${TLS_TEST_PLAY_PAUSE:-} ]]; then pause_flags=(-DTLS_DEVICE_WIIKIT=1); fi
"${CXX:-c++}" "${pause_flags[@]}" -std=gnu++20 -UNDEBUG -ffp-contract=off -DTLS_PORTABLE=1 -DTLS_PROBE=1 \
    -I"$rt" -Iandroid/native -I"$host/sdl/include-revision" -I"$sdl/include" \
    android/tests/interpolation.cpp "${objects[@]}" "$host/runtime/librecomp.a" \
    -Wl,--wrap=SDL_GL_SwapWindow,--wrap=eglSwapBuffers,--wrap=glClientWaitSync,--wrap=glInvalidateFramebuffer -lGLESv2 -lEGL -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -o "$out/check"
export SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1
unset WIIKIT_INTERP_ALWAYS WIIKIT_INTERP_FROM
unset TLS_LEGACY_PACING WIIKIT_SNAP WIIKIT_FLASHFIX WIIKIT_INTERPDUMP
unset TLS_021_UPLOADS TLS_020_TARGETS TLS_018_PACING TLS_017_PACING TLS_016_GPU TLS_015_TIMING TLS_FIXED_PRESENTER TLS_TEST_PRESSURE TLS_TEST_CUT TLS_TEST_MOTION WIIKIT_INTERP_CUTS
unset TLS_TEST_PRESENTER TLS_TEST_SHADER_CACHE TLS_TEST_CACHE_PASS TLS_SYNC_SHADERS WIIKIT_STANDIN
unset TLS_TEST_030 TLS_NO_ASYNC_SHADERS TLS_BOOTSTRAP_SHADERS TLS_TEST_ASYNC TLS_TEST_ATTACHMENT TLS_TEST_WALK
TLS_TEST_MATERIALS=1 "$out/check" 1 60
test_spatial() {
    TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=companion "$out/check" 3 60
    TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=rigid-grip "$out/check" 3 60
    # Run with and without telemetry. The correction must work with
    # recording disabled. Replay the results from the actual GLES run.
    TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=spatial "$out/check" 3 60
    TLS_TEST_GUARD_DIR="$out" TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=spatial "$out/check" 3 60
    "${CXX:-c++}" -std=c++20 -O2 -ffp-contract=off -Iandroid/native android/tools/replay_motion.cpp -o "$out/replay-motion"
    "$out/replay-motion" "$out/motion.bin" --threshold .8 | tee "$out/replay.txt"
    local expected=4
    if [[ -n ${TLS_TEST_SPATIAL_SWEEP:-} ]]; then expected=64; fi
    grep -q "flagged $expected, repaired $expected, mismatches 0" "$out/replay.txt"
    grep -q 'Final flags among retained samples, kept 0, repaired 0' "$out/replay.txt"
    TLS_TEST_GUARD_DIR="$out" TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=companion "$out/check" 3 60
    "$out/replay-motion" "$out/motion.bin" | grep 'Retained shared repairs 4, rigid draws 0'
    TLS_TEST_GUARD_DIR="$out" TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=rigid-grip "$out/check" 3 60
    "$out/replay-motion" "$out/motion.bin" | grep 'Retained shared repairs 0, rigid draws 22'
}
if [[ -n ${TLS_TEST_PLAY_PAUSE:-} ]]; then
    TLS_TEST_PRESENTER=1 timeout 20s "$out/check" 3 60
    exit 0
fi
if [[ -n ${TLS_TEST_WEAPON_DIR:-} ]]; then
    TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=rigid-grip "$out/check" 3 60
    exit 0
fi
if [[ -n ${TLS_TEST_SPATIAL_ONLY:-} ]]; then
    test_spatial
    exit 0
fi
test_masks() {
    local scale="$1" scene
    for scene in 0 1 2 3 4 5; do
        TLS_MASK_SCENE="$scene" TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK=masks "$out/check" "$scale" 60
    done
}
if [[ -n ${TLS_TEST_MASKS_ONLY:-} ]]; then
    for scale in 1 1.5 2 2.5 3; do test_masks "$scale"; done
    exit 0
fi
test_live_shaders() {
    TLS_TEST_ASYNC=1 TLS_TEST_SHADER_CACHE="$out/live" "$out/check" 3 60
    TLS_TEST_ASYNC=1 TLS_SYNC_SHADERS=1 TLS_BOOTSTRAP_SHADERS=1 TLS_TEST_SHADER_CACHE="$out/bootstrap" "$out/check" 3 60
}
if [[ -n ${TLS_TEST_ASYNC_ONLY:-} ]]; then
    test_live_shaders
    exit 0
fi
if [[ -n ${TLS_TEST_CACHE_SUITE_ONLY:-} ]]; then
    export TLS_TEST_CACHE_SUITE="$out/suite"
    for slot in 6 0 3 4 5 2 1 7 1 3 5; do
        # The short route must be self-sufficient, even on a fresh install.
        if [[ $slot == 7 ]]; then export TLS_TEST_CACHE_SUITE="$out/fast"; fi
        TLS_TEST_CACHE_SLOT="$slot" "$out/check" 3 60
    done
    exit 0
fi
if [[ -z ${TLS_TEST_CAPTURE_ONLY:-} ]]; then
    if [[ -n ${TLS_TEST_MOTION_COMPARE:-} ]]; then
        # Negative controls. The old policy must exhibit the known errors,
        # and both policies must render the original frames correctly.
        echo "Reference motion (0.30)"
        for mode in slide siblings passes start mirror mixed reorder pivot joints lighting orbit zoom; do
            TLS_TEST_030=1 TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK="$mode" "$out/check" 3 60
        done
        echo "Improved motion (0.42)"
    fi
    TLS_TEST_ATTACHMENT=1 "$out/check" 3 60
    for mode in slide siblings passes start mirror mixed reorder pivot joints lighting orbit zoom vaults moving centred poses lights torch sections rigid-swap indexed-swap ordinary-swap rigid-turn history shadow shadow-moving shadow-off shadow-guards shadow-rigid shadow-rigid-off proxy-moving proxy-fixed proxy-conflict proxy-joints proxy-palette proxy-teleport proxy-reused proxy-off proxy-bridge-control proxy-bridge-joints proxy-bridge-light proxy-proof-alias proxy-proof-sibling proxy-proof-duplicate proxy-proof-endpoints proxy-proof-swap proxy-proof-owner proxy-proof-light proxy-proof-history receiver-split receiver-stq receiver-offset receiver-generic receiver-multi receiver-alias s49-normals s49-mesh s49-view s49-light s49-additive spike inherit draw-order projected; do
        TLS_TEST_ATTACHMENT=1 TLS_TEST_WALK="$mode" "$out/check" 3 60
    done
    test_spatial
    test_masks 3
    if [[ -n ${TLS_TEST_ATTACHMENT_ONLY:-} ]]; then exit 0; fi
    TLS_TEST_MOTION=1 "$out/check" 3 60
    if [[ -n ${TLS_TEST_MOTION_ONLY:-} ]]; then exit 0; fi
fi
capture=${TLS_TEST_CAPTURE_DIR:-$out/trace15}
mkdir -p "$capture"
TLS_TEST_TRACE="$capture" TLS_TEST_PRESENTER=1 "$out/check" 3 60
if [[ -n ${TLS_TEST_CAPTURE_ONLY:-} ]]; then exit 0; fi
TLS_TEST_CUT=1 "$out/check" 3 60
TLS_TEST_PRESSURE=1 TLS_TEST_PRESENTER=1 "$out/check" 3 60
TLS_020_TARGETS=1 TLS_TEST_PRESSURE=1 TLS_TEST_PRESENTER=1 "$out/check" 3 60
TLS_018_PACING=1 TLS_TEST_PRESSURE=1 TLS_TEST_PRESENTER=1 "$out/check" 3 60
TLS_017_PACING=1 TLS_TEST_PRESSURE=1 TLS_TEST_PRESENTER=1 "$out/check" 3 60
TLS_016_GPU=1 TLS_TEST_PRESSURE=1 TLS_TEST_PRESENTER=1 "$out/check" 3 60
for scale in 1 1.5 2 2.5 3; do
    "$out/check" "$scale" 30
    "$out/check" "$scale" 60
done
TLS_LEGACY_PACING=1 "$out/check" 1 60
TLS_021_UPLOADS=1 "$out/check" 3 60

test_live_shaders
# Use independent processes to exercise disk persistence and driver binaries.
export TLS_NO_ASYNC_SHADERS=1
export TLS_TEST_SHADER_CACHE="$out/learned"
TLS_TEST_CACHE_PASS=cold "$out/check" 3 60
sources=("$TLS_TEST_SHADER_CACHE"/sources2/*.src)
[[ ${#sources[@]} == 1 && -s ${sources[0]} && ! -e ${sources[0]}.part ]]
# A damaged entry from a previous install must be relearned.
printf broken >"${sources[0]}"
TLS_TEST_CACHE_PASS=cold "$out/check" 3 60
TLS_TEST_CACHE_PASS=first-restart "$out/check" 3 60
TLS_TEST_CACHE_PASS=binary-restart "$out/check" 3 60
unset TLS_TEST_030 TLS_NO_ASYNC_SHADERS
TLS_SYNC_SHADERS=1 TLS_TEST_SHADER_CACHE="$out/legacy" TLS_TEST_CACHE_PASS=sync "$out/check" 3 60
WIIKIT_STANDIN=0 TLS_TEST_SHADER_CACHE="$out/fallback" TLS_TEST_CACHE_PASS=unsupported "$out/check" 3 60

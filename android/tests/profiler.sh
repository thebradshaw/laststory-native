#!/usr/bin/env bash
# Run after android/build.py --portable --host-test. No GPU or disc required.
# The count test can run under QEMU with CXX=aarch64-linux-android28-clang++
# and RUNNER=/path/to/qemu-aarch64. Compare wall times only on a native host.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
rt=${TLS_TEST_RUNTIME:-build/android/stage/wiikit/runtime}
python3 - "$rt/video.cpp" "$out" <<'PY'
# Isolate the actual Android timing code from SDL, the GL driver and replay.
from pathlib import Path
import sys
source, out = map(Path, sys.argv[1:])
if not source.is_file():
    sys.exit("Stage the portable renderer with python3 android/build.py --portable --host-test")
s = source.read_text()
def block(start, end):
    a = s.index(start)
    return s[a:s.index(end, a)]
if 'prof_draw = weight;' not in s:
    sys.exit("Expected the 0.14 sampled profiler. Restage the Android runtime.")
(out / "stages.inc").write_text(block("enum { PR_DRAW,", "// (build 52:"))
(out / "scope.inc").write_text(block("struct ProfScope {", "uint32_t xf_lo"))
(out / "timer.inc").write_text(block("ProfScope::~ProfScope() {", "void interp_frame_end();"))
# No nested ghost draw in this workload.
(out / "draw.inc").write_text(block("    static uint32_t drawn = 0;", "    const uint8_t* vtx = pieces + 4;")
                             + "    prof_draw = weight;\n")
PY

cat > "$out/check.cpp" <<'CPP'
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#define TLS_PORTABLE
#include "stages.inc"
bool mid_mode = false, g_vperf_on = false;
constexpr bool tls_steps = true; // ARM64 portable mode, including on x86 hosts.
struct { uint64_t shader_ns; } phone_output{};
uint64_t trace_shader_ns = 0;
uint32_t prof_draw = 0;
using Clock = std::chrono::steady_clock;
uint64_t reads = 0;
uint64_t prof_ticks() {
#ifdef MEASURE
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
#else
    return ++reads; // One synthetic nanosecond per clock read.
#endif
}

#ifdef BASELINE
// 0.13 forced every scope on in ARM64 portable mode.
struct ProfScope {
    int k;
    uint32_t times;
    uint64_t t;
    explicit ProfScope(int stage, uint32_t = 1) : k(stage), times(1), t(prof_ticks()) {}
    ~ProfScope();
};
#else
#include "scope.inc"
#endif
#include "timer.inc"

void draw() {
#ifdef BASELINE
    static uint32_t drawn = 0;
    prof_draw = ++drawn % 8 ? 0 : 8;
    ProfScope prof_(PR_DRAW, prof_draw);
#else
#include "draw.inc"
#endif
    { ProfScope p(PR_SHADER); }
    { ProfScope p(PR_STATE, prof_draw); }
    { ProfScope p(PR_UBO, prof_draw); }
    { ProfScope p(PR_TEX, prof_draw); }
    { ProfScope p(PR_VBO, prof_draw), nested(PR_GLDRAW, prof_draw); }
}

void frame() {
    static uint32_t loads = 0;
    for (int i = 0; i < 2400; ++i) {
        for (int m = 0; m < 2; ++m) { ProfScope p(PR_XF, ++loads % 16 ? 0 : 16); }
        draw();
    }
}

int main() {
    frame();
#ifdef MEASURE
    std::array<double, 125> samples;
    for (double& us : samples) {
        const auto start = Clock::now();
        frame();
        us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    }
    std::sort(samples.begin(), samples.end());
    std::printf("Median %.1f us per synthetic frame over %zu trials\n", samples[samples.size()/2], samples.size());
#else
    assert(prof_ns[0][PR_SHADER] == 2400 && phone_output.shader_ns == 1 && trace_shader_ns == 1);
    for (auto k : {PR_STATE, PR_UBO, PR_TEX, PR_GLDRAW}) assert(prof_ns[0][k] == 2400);
    assert(prof_ns[0][PR_VBO] == 7200); // Includes the nested GL draw.
#ifdef BASELINE
    assert(reads == 43200);
#else
    assert(reads == 7800 && !prof_ns[0][PR_XF] && !prof_ns[0][PR_DRAW]);
    assert(ProfScope::weight(PR_COPY, 1) == 1 && ProfScope::weight(PR_TEXUP, 1) == 1);
#endif
    std::printf("Clock reads %llu\n", (unsigned long long)reads);
#endif
}
CPP
echo "Profiler only, 2,400 synthetic draws and 4,800 matrix writes per frame"
for mode in baseline sampled; do
    flags=(-std=c++20 -O3 -UNDEBUG "$out/check.cpp" -o "$out/check")
    if [[ $mode == baseline ]]; then flags+=(-DBASELINE); fi
    printf '%s  ' "$mode"
    if [[ -n ${RUNNER:-} ]]; then
        "${CXX:-c++}" "${flags[@]}" -static
        "$RUNNER" "$out/check"
    else
        "${CXX:-c++}" "${flags[@]}"
        "$out/check"
        "${CXX:-c++}" "${flags[@]}" -DMEASURE
        "$out/check"
    fi
done

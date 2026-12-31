#!/usr/bin/env bash
# Standalone host test. Build a wire fixture independently of the logger.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Iandroid/native \
    android/tools/replay_motion.cpp -o "$out/replay_motion"
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Iandroid/native -x c++ -o "$out/shared" - <<'CPP'
#include "motion_shared.h"
#include <cassert>
int main() {
    using namespace tls_guard;
    SharedDecisions table;
    Sample a{};
    a.frame = 100; a.owner = 37; a.view = 2; a.tag = 0xabc;
    a.flags = Anchored | Indexed | Suspect | Repaired | Seam;
    assert(!table.contains(a));
    table.add(a);
    table.add(a);
    Sample b = a;
    b.row = 9; b.draw = 28; b.vertex = 27; b.key = 345;
    b.flags = Anchored | Indexed | Kept;
    b.payload[11] = 2.f;
    b.payload[36] = 3.f;
    assert(table.contains(b));
    for (unsigned i = 12; i < 36; ++i) {
        Sample c = b;
        c.payload[i] = -0.f;
        assert(!table.contains(c));
    }
    auto c = b; ++c.frame; assert(!table.contains(c));
    c = b; ++c.owner; assert(!table.contains(c));
    c = b; ++c.view; assert(!table.contains(c));
    c = b; c.tag += 4; assert(!table.contains(c));
    auto reject = [&](const Sample& sample) {
        assert(!table.contains(sample));
        SharedDecisions other;
        other.add(sample);
        assert(!other.contains(sample) && !other.contains(a));
    };
    c = b; c.owner = 0; reject(c);
    c = b; c.tag = 0; reject(c);
    for (unsigned bits = 1; bits < 4; ++bits) {
        c = b; c.tag |= bits; reject(c);
    }
    for (unsigned flag : {Anchored, Indexed, Previous, NoCamera}) {
        c = b; c.flags ^= flag; reject(c);
    }
    table.clear();
    assert(!table.contains(a));
}
CPP
"$out/shared"
python3 - "$out" <<'PY'
from pathlib import Path
import struct, subprocess, sys

root = Path(sys.argv[1])
capture = root / "motion.bin"
raw = bytearray(64 + 256*512)
struct.pack_into("<8sIIIIQIIQQQ", raw, 0, b"TLSMOT38", 1, 512, 256, 0, 123456, 7, 0, 300, 10, 9)
suspect, repaired, previous, seam, kept_mesh, no_camera = 1, 2, 4, 8, 512, 1024

def sample(index, flags, offset, score, limit):
    # Identical real endpoints, eye depth 1, y scale 500 pixels per unit.
    base = [1,0,0,0, 0,1,0,0, 0,0,1,-1]
    proposed = base.copy()
    proposed[7] = offset
    final = base if flags & repaired else proposed
    payload = base + base + proposed + final + [0.]*64
    for z in (56, 59, 62, 65):
        payload[z] = -1.
    payload[68] = 1.
    struct.pack_into("<QQ8I4f112f", raw, 64+index*512, 100+index, 2**63+9,
                     index, 7, 1, 0xabc, 3, 2, flags, 4, score, limit, 1920., 1000., *payload)

sample(0, previous | suspect | repaired, .20, 100., 28.)
# The flag survives in a deliberately kept draw. KeptMesh is independent.
sample(1, previous | suspect | no_camera, .16, 80., 28.)
sample(2, seam | no_camera | suspect | repaired | kept_mesh, .30, 150., 50.)
sample(3, previous, .05, 25.0002, 28.)  # allow a small rounding difference
sample(4, previous, .02, 10., 28.)
sample(5, previous, .00, 0., 28.)
# An incompletely written record must be skipped, even with invalid payload.
struct.pack_into("<f", raw, 64+6*512+48, float("nan"))

def run(data, status, *args):
    capture.write_bytes(data)
    p = subprocess.run([root / "replay_motion", capture, *args], capture_output=True, text=True)
    assert p.returncode == status, (p.returncode, p.stdout, p.stderr)
    return p.stdout + p.stderr

report = run(raw, 0, "--threshold", "0.8")
for text in ("Replayed 6 samples, skipped 1 incomplete, flagged 3, repaired 2, mismatches 0",
             "kept 1, repaired 0", "would flag 4 retained samples, 1 changed decisions",
             "frame 102 draw 2", "key 8000000000000009", "action kept"):
    assert text in report, report
top = [line for line in report.splitlines() if line.startswith("Slot")]
assert len(top) == 5 and top[0].startswith("Slot 2 ") and "action repaired" in top[0]
assert "would flag 1 retained samples" in run(raw, 0, "--threshold", "3")
assert "mismatches 0" in run(raw, 0)
print("PASS motion replay, seam, kept suspect, rounding, threshold multipliers and top five")

def changed(offset, fmt, value):
    bad = raw.copy()
    struct.pack_into("<"+fmt, bad, offset, value)
    return bad

for offset, fmt, value, why in [
        (64+48, "f", 102., "score/limit/flag"),
        (64+52, "f", 29., "score/limit/flag"),
        (64+40, "I", previous, "score/limit/flag"),
        (64+40, "I", previous | suspect, "action"),
        (64+64+4*(36+7), "f", .1, "final transform"),
        (64+512+64+4*(36+7), "f", 0., "final transform"),
        (64+2*512+64+4*63, "f", .1, "final transform")]:
    assert why in run(changed(offset, fmt, value), 1)
for offset, fmt, value in [(0, "I", 0), (8, "I", 2), (12, "I", 64), (16, "I", 42),
                           (24, "Q", 0), (32, "I", 257), (48, "Q", 999),
                           (64+36, "I", 10), (64+48, "f", float("nan")),
                           (64+60, "f", 0), (64+64, "f", float("inf"))]:
    run(changed(offset, fmt, value), 2)
for bad in (raw[:-1], raw+b"!", b""):
    run(bad, 2)
for factor in ("0", "-3", "inf", "nan", "2x"):
    run(raw, 2, "--threshold", factor)
for options in (("--compare-shared", "--compare-shared"), ("--threshold",),
                ("--threshold", "2", "--threshold", "3"), ("--unknown",)):
    run(raw, 2, *options)
print("PASS detects modified decisions, inconsistent outputs, malformed files and invalid arguments")

anchored, indexed, shared, rigid = 16, 32, 2048, 4096
actor = anchored | indexed
def slot(i, offset=0):
    return 64 + 512*i + offset

# Two parts using a rejected joint in different rows, both retained before
# the original rejection. A second copy of the rejection must not double count.
sample(0, actor | kept_mesh, .2, 100., 155.)
sample(1, actor, .2, 100., 155.)
sample(2, actor | seam | suspect | repaired, .2, 100., 50.)
sample(3, actor | seam | suspect | repaired, .2, 100., 50.)
for i in (1, 2, 3):
    struct.pack_into("<Q", raw, slot(i), 100)
    struct.pack_into("<I", raw, slot(i, 32), 3*i + 3)
expected = "change 2 retained draws across 1 game tick, preserving 2 original repairs"
assert expected in run(raw, 0, "--compare-shared")
assert expected in run(raw, 0, "--threshold", "3", "--compare-shared")
for offset in (0, 20, 24, 28):
    assert "change 1 retained" in run(changed(slot(1, offset), "I", 4), 0, "--compare-shared")
assert "change 1 retained" in run(changed(slot(1, 64+4*12), "f", 1.1), 0, "--compare-shared")
adjusted = changed(slot(1, 64+4*24), "f", 1.1)
struct.pack_into("<f", adjusted, slot(1, 64+4*36), 1.1)
assert "change 1 retained" in run(adjusted, 0, "--compare-shared")

# A shared point may be carried when its companion is carried or is left
# to interpolate independently, even if the original rejection was evicted.
sample(0, actor | shared | repaired | rigid, .2, 100., 155.)
sample(1, actor | shared | repaired | seam, .2, 100., 155.)
for j, y in [(57, .1), (60, .24), (63, .24)]:
    struct.pack_into("<f", raw, slot(1, 64+4*(j+1)), y)
struct.pack_into("<I", raw, 32, 2) # Only these two draws survived.
report = run(raw, 0, "--compare-shared", "--threshold", "1")
assert "flagged 0, repaired 2, mismatches 0" in report
assert "Retained shared repairs 2, rigid draws 1" in report
assert "Shared comparison skipped" in report
assert "mismatches 0" in run(changed(slot(1, 64+4*64), "f", .1), 0)
assert "final transform" in run(changed(slot(1, 64+4*64), "f", .16), 1)
assert "final transform" in run(changed(slot(1, 64+4*43), "f", .2), 1)
for flags in (actor | shared, actor | repaired, actor | shared | repaired | no_camera):
    assert "action" in run(changed(slot(0, 40), "I", flags), 1)
print("PASS shared rejection identity, draw order, independent seam and retained subset replay")
PY

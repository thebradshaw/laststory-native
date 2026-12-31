#!/usr/bin/env bash
# Build a CPU-only pose replay executable with the same renderer as the APK.
# Stage the host runtime with python3 android/build.py --portable --host-test.
set -euo pipefail
if [[ $# != 1 && ( $# != 2 || ${2:-} != --self-test ) ]]; then
    echo "Usage: $0 output-executable [--self-test]" >&2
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
sdl=$(sed -n 's/^SDL3_SOURCE_DIR:STATIC=//p' "$host/CMakeCache.txt")
mapfile -d '' objects < <(find "$host/runtime/CMakeFiles/"{wiikit_core,wiikit_hw,wiiboot}.dir \
    -name '*.cpp.o' ! -name video.cpp.o ! -name entry.cpp.o -print0)
"${CXX:-c++}" -std=gnu++20 -UNDEBUG -ffp-contract=off -DTLS_PORTABLE=1 -DTLS_PROBE=1 \
    -I"$rt" -Iandroid/native -I"$host/sdl/include-revision" -I"$sdl/include" \
    android/tools/weapon_replay.cpp "${objects[@]}" "$host/runtime/librecomp.a" \
    -lGLESv2 -lEGL -L"$host/lib" -Wl,-rpath,"$host/lib" -lSDL3 -o "$out"
[[ ${2:-} == --self-test ]] || exit 0

# Independent little-endian writer. The camera and rigid model move as in
# rigid_grip.inc, giving an analytic 9 pixel step at each intermediate pose.
python3 - "$out" <<'PY'
import csv
from pathlib import Path
from struct import pack
import subprocess
import sys
import tempfile


def fixture(path, ticks=12, gap=None, dropped=None, cut=None, wrong=None, bad=None):
    stride, capacity = 524288, 120
    def affine(x, z):
        return [1, 0, 0, x, 0, 1, 0, 0, 0, 0, 1, z]
    with path.open("wb") as fp:
        fp.truncate(64 + stride * capacity)
        fp.write(pack("<8s4I5Q", b"TLSWPN40", 1, stride, capacity, 0, 123, ticks, 0, 0, 0))
        for i in range(ticks):
            fp.seek(64 + i % capacity * stride)
            root, camera = -.125 + i * .025, -i * .00625
            tag = 0x8a2 if i in (4, 6, 8) else 0x892
            raw = affine(root + camera, -1)
            mid = affine(root + camera - .009375, -1)
            pre = mid.copy()
            if i == wrong:
                pre[3] += .125
            frame = i + 1 + int(gap is not None and i >= gap)
            row = 62 if i == bad else 0
            flags = 2 if i == cut else int(i > 0)
            fp.write(pack("<QQ4I4f4I", i+1, frame, 2, 1, flags, 0,
                          0, 0, 1920, 1344, 1, int(i == dropped), 0, 0))
            fp.write(pack("<4I15f", 0, 0, 0, 1, 0, 0, 0, *affine(camera, 0)))
            fp.write(pack("<4I15f", tag, 81, row, 1, root, 0, -1, *raw))
            fp.write(pack("<2Q8I66f2I", 111, 112, 3, 81, tag, row, 1, 1, flags & 1,
                          12, *raw, *pre, *mid, *([0]*30), 4, 2))


with tempfile.TemporaryDirectory() as tmp:
    src, dst = Path(tmp)/"weapon.bin", Path(tmp)/"out.csv"
    def run(**kw):
        fixture(src, **kw)
        p = subprocess.run([sys.argv[1], src, dst], capture_output=True, text=True)
        if "bad" in kw:
            assert p.returncode and not dst.exists()
            return
        assert p.returncode == 0, p.stderr
        with dst.open() as fp:
            rows = list(csv.DictReader(fp))
        dst.unlink()
        assert sum(float(r["error"]) > 1e-4 for r in rows) == int("wrong" in kw)
        return rows
    result = run()
    assert len(result) == 11
    for i, r in enumerate(result, 1):
        assert (r["frame"], r["part"], r["load"]) == (str(i+1), "0", "1")
        assert abs(960 * (1 + float(r["m3"])) - (840 + i * 18 - 9)) < .001
    assert len(run(dropped=4)) == 9
    assert len(run(gap=4)) == 10
    assert len(run(cut=4)) == 10
    assert len(run(wrong=4)) == 11
    assert len(run(ticks=162)) == 119
    run(bad=4)
    print("PASS rigid pose replay, tag changes, gaps, incomplete frames, cuts, parity, ring wrap and invalid rows")
PY

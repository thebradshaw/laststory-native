#!/usr/bin/env bash
# Run after python3 android/build.py --portable --host-test. No disc or device needed.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mkdir "$out/mock"
"${CXX:-c++}" -std=c++20 -O2 -UNDEBUG -Iandroid/native android/tests/display_stats.cpp -o "$out/mock-android"
"$out/mock-android" "$out/mock"
TLS_TEST_CAPTURE_ONLY=1 TLS_TEST_CAPTURE_DIR="$out/trace15" bash android/tests/interpolation.sh
javac -d "$out" android/java/TraceArchive.java android/tests/TraceFixture.java
java -cp "$out" org.laststory.nativeport.TraceFixture "$out"
"${CXX:-c++}" -std=c++20 -O2 -Iandroid/native android/tools/replay_trace.cpp -lEGL -o "$out/replay"
"${CXX:-c++}" -std=c++20 -O2 -ffp-contract=off -Iandroid/native android/tools/replay_motion.cpp -o "$out/motion"
for mode in visual timing; do
    python3 android/tools/gameplay_trace.py --input "$out/$mode.zip" --out "$out/$mode" > "$out/$mode.log"
    cmp "$out/trace15/motion.bin" "$out/$mode/motion.bin"
    "$out/motion" "$out/$mode/motion.bin" | grep 'mismatches 0'
    cmp "$out/trace15/frames.bin" "$out/$mode/frames.bin"
    "$out/replay" "$out/$mode/frames.bin" > "$out/$mode.replay"
    "$out/replay" --targets "$out/$mode/frames.bin" > "$out/$mode.csv"
    test "$(wc -l < "$out/$mode.csv")" -eq 13
    grep 'due 12/12 | target 12/12 .*spacing decisions 12/12' "$out/$mode.replay"
done
cmp "$out/timing/frames.csv" "$out/visual/frames.csv"
cmp "$out/timing.replay" "$out/visual.replay"
python3 - "$out" <<'PY'
from pathlib import Path
import sys, csv, zipfile, json
out = Path(sys.argv[1])
for mode in ['timing', 'visual']:
    files = {'metadata.txt', 'frames.bin'}
    if mode == 'visual': files.add('scenes.bin')
    motion = out / 'trace15/motion.bin'
    files.add('motion.bin')
    with zipfile.ZipFile(out / (mode + '.zip')) as f:
        assert set(f.namelist()) == files
        assert f.read('motion.bin') == motion.read_bytes()
    rows = list(csv.DictReader((out / mode / 'frames.csv').open()))
    samples = list(csv.DictReader((out / mode / 'motion.csv').open()))
    assert len(samples) >= 5 and not any(int(s['anomaly']) for s in samples)
    assert sum(bool(s['middlePicture']) and bool(s['realPicture']) for s in samples) == 5
    assert len(rows)==12 and sum(int(r['flags']) & 256 != 0 for r in rows)==2
    assert len({r['segment'] for r in rows})==2
    assert all(int(r['flags']) & 512 for r in rows)
    assert sum(int(r['draws']) for r in rows)==12 and sum(int(r['behind']) for r in rows)==1
    assert json.loads((out / mode / 'trace.json').read_text())
    html = (out / mode / 'index.html').read_text()
    report = (out / mode / 'summary.txt').read_text()
    assert 'TLS 0.23 ' in report and '0.21 pacing' in report
    assert ('Rolling capture' in report)==(mode=='visual')
    assert ('iVBORw0KGgo' in html)==(mode=='visual')
print("PASS   GX → Android ZIP → private timeline and scheduler replay, with and without images")
PY

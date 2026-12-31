#!/usr/bin/env bash
# Measure the real GLES output, export through the Android writer, then
# independently recover both landmark tracks from the numeric replay.
set -euo pipefail
cd "$(dirname "$0")/../.."
root=${TLS_WALK_TEST_ROOT:-$(mktemp -d)}
if [[ -z ${TLS_WALK_TEST_ROOT:-} ]]; then trap 'rm -rf "$root"' EXIT; fi
mkdir -p "$root/trace15"
TLS_TEST_WEAPON_DIR="$root/trace15" bash android/tests/interpolation.sh
javac -d "$root" android/java/TraceArchive.java android/tests/TraceFixture.java
java -Xmx16m -cp "$root" org.laststory.nativeport.TraceFixture "$root" weapon
bash android/tests/weapon_replay.sh "$root/replay" --self-test
python3 android/tools/weapon_walk.py --input "$root/visual.zip" --out "$root/review" --frame 4 \
    --blade 149 78.75 --hilt 149 101.25 --baseline "$root/replay"
python3 android/tests/verify_weapon_walk.py "$root"
# The same capture without thumbnails must reuse the same local points.
python3 android/tools/weapon_walk.py --input "$root/timing.zip" --out "$root/recheck" \
    --landmarks "$root/review/landmarks.json" --baseline "$root/replay" --candidate "$root/replay" --max-extra .01
# Warm the matcher and reuse the tag in an additional pass before comparing.
python3 android/tools/weapon_walk.py --input "$root/timing.zip" --out "$root/history" \
    --landmarks "$root/review/landmarks.json" --baseline "$root/replay" --candidate "$root/replay" \
    --idle-start --duplicate-pass 0x51 --max-extra .01
python3 android/tests/weapon_history.py "$root/review/weapon.bin" "$root/replay" "$root/review/landmarks.json"

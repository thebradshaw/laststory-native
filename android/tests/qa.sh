#!/usr/bin/env bash
# Run locally against the fixed private benchmark. No phone, disc or game save.
set -euo pipefail
cd "$(dirname "$0")/../.."
corpus=${TLS_QA_DIR:-build/android/qa}
if [[ ! -s $corpus/reference19.json || ! -d $corpus/inputs ]]; then
    echo "Missing private performance fixtures. See android/README.md." >&2
    exit 1
fi
unset TLS_TEST_CAPTURE_ONLY TLS_TEST_CAPTURE_DIR TLS_TEST_MOTION_ONLY TLS_TEST_HOST TLS_TEST_RUNTIME
python3 android/tools/qa.py --against "$corpus/reference19.json" "$corpus"/inputs/*.bin
# Restage from source. Reusing an old video.cpp here can give a false pass.
python3 android/build.py --portable --host-test --jobs "${JOBS:-4}"
if [[ ${1:-} == --quick ]]; then
    TLS_TEST_MOTION_ONLY=1 bash android/tests/interpolation.sh
else
    TLS_RVZ_TEST="$PWD/build/android/host-portable/rvz-test" python3 -m unittest discover -s android/tests
    for test in render_options presenter interpolation gameplay_trace trace_scenes shader_warmup gles_stream restart; do
        bash "android/tests/$test.sh"
    done
fi
echo "PASS   Local pacing and graphics checks"

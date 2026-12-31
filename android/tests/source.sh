#!/usr/bin/env bash
# Test the same host and Android RVZ reader variants with synthetic inputs.
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 android/rvz_codecs.py
host="$PWD/build/android/host-inputs"
cmake -G Ninja -S android/host -B "$host" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$host" --parallel "${JOBS:-4}"
export TLS_RVZ_TEST="$host/rvz-test"
export TLS_RVZ_INPUTS="$host/rvz-inputs"
export TLS_RVZ_INPUTS_TEST="$host/rvz-inputs-test"
python3 -m unittest discover -s android/tests -v

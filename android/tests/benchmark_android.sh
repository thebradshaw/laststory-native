#!/usr/bin/env bash
# Linux x86_64. Reuse the Android launcher's exact DEX and the x86_64 SDL
# from a portable build. Isolate the test with a separate package and key.
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${ANDROID_HOME:?Set ANDROID_HOME}"
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME}"
: "${JAVA_HOME:?Set JAVA_HOME}"
export PATH="$ANDROID_HOME/build-tools/36.0.0:$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin:$JAVA_HOME/bin:$PATH"
d=build/android/benchmark-test
libs=build/android/portable/x86_64/lib
dex=build/android/static-portable/arm64-v8a/apk/classes.dex
if [[ ! -f "$dex" ]]; then dex=build/android/portable/x86_64/apk/classes.dex; fi
if [[ ! -f "$libs/libSDL3.so" || ! -f "$dex" ]]; then
    echo "Run python3 android/build.py --portable --abi x86_64 first" >&2
    exit 1
fi
mkdir -p "$d"
x86_64-linux-android28-clang++ -O2 -std=c++20 -fPIC -shared -static-libstdc++ \
    -Iandroid/native -Ibuild/android/SDL3-3.2.24/include android/tests/benchmark_android.cpp \
    -L"$libs" -lSDL3 -llog -Wl,--no-undefined -o "$d/libmain.so"
llvm-strip --strip-unneeded "$libs/libSDL3.so" -o "$d/libSDL3.so"
python3 - "$d" <<'PY'
import sys
from pathlib import Path
from xml.etree import ElementTree as ET
android = "{http://schemas.android.com/apk/res/android}"
ET.register_namespace("android", android[1:-1])
manifest = ET.parse("android/PortableManifest.xml")
app = manifest.find("application")
app.set(android + "label", "TLS Bench Test")
app.set(android + "debuggable", "true")
for activity in app.findall("activity"):
    name = activity.get(android + "name")
    if name.endswith(".ImportActivity"):
        activity.set(android + "name", "org.laststory.nativeport.BenchmarkActivity")
    elif not name.endswith(".MainActivity"):
        app.remove(activity)
manifest.write(Path(sys.argv[1]) / "AndroidManifest.xml", encoding="utf-8")
PY
aapt2 compile --dir android/res -o "$d/resources.zip"
aapt2 link -I "$ANDROID_HOME/platforms/android-36/android.jar" --manifest "$d/AndroidManifest.xml" \
    --rename-manifest-package org.laststory.benchtest.portable -o "$d/base.apk" "$d/resources.zip"
python3 - "$d" "$dex" <<'PY'
import sys, zipfile
from pathlib import Path
d = Path(sys.argv[1])
with zipfile.ZipFile(d / "base.apk", "a") as apk:
    apk.write(sys.argv[2], "classes.dex", zipfile.ZIP_DEFLATED)
    for name in ("libmain.so", "libSDL3.so"):
        apk.write(d / name, "lib/x86_64/" + name, zipfile.ZIP_STORED)
PY
zipalign -f -P 16 4 "$d/base.apk" "$d/aligned.apk"
if [[ ! -f "$d/test.jks" ]]; then
    keytool -genkeypair -keystore "$d/test.jks" -alias localtest -keyalg RSA -keysize 2048 \
        -validity 3650 -storepass android -keypass android -dname CN=LocalTest
fi
apksigner sign --ks "$d/test.jks" --ks-pass pass:android --out "$d/fixture.apk" "$d/aligned.apk"
apksigner verify "$d/fixture.apk"
echo "Synthetic Android test only    $d/fixture.apk"

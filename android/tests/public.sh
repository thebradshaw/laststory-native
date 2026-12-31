#!/usr/bin/env bash
# No disc, private input ZIP, account or release signing key needed.
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${ANDROID_HOME:?Set ANDROID_HOME}"
: "${JAVA_HOME:?Set JAVA_HOME}"
export PATH="$JAVA_HOME/bin:$ANDROID_HOME/build-tools/36.0.0:$ANDROID_HOME/cmake/3.22.1/bin:$PATH"
export ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-$ANDROID_HOME/ndk/28.2.13676358}"
python3 -m unittest discover -s android/tests -p test_release.py
python3 -m unittest discover -s android/tests -p test_public_apk.py
python3 android/build.py --public --jobs "${JOBS:-4}"
version=$(python3 -c 'from xml.etree.ElementTree import parse; print(parse("android/PortableManifest.xml").getroot().get("{http://schemas.android.com/apk/res/android}versionName"))')
apk="build/android/public/arm64-v8a/TLS-Preview-$version-arm64-v8a.apk"
apksigner verify "$apk"
zipalign -c -P 16 4 "$apk"
python3 android/tools/check_public_apk.py "$apk"
info=$(aapt2 dump badging "$apk")
grep -Fq "package: name='org.laststory.nativeport.preview.portable'" <<<"$info"
grep -Fq "application-label:'TLS Preview'" <<<"$info"
grep -Fq "launchable-activity: name='org.laststory.nativeport.ImportActivity'" <<<"$info"
grep -Fq 'ic_launcher.xml' <<<"$info"
grep -Fq "native-code: 'arm64-v8a'" <<<"$info"
sha256sum "$apk"

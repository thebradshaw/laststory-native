#!/bin/sh
# Builds the phone check APK without Gradle: NDK clang for the native parts, javac + d8 for
# the activity, aapt2 for the package, zipalign + apksigner to sign it.
#   ANDROID_SDK=/opt/android/sdk KEYSTORE=probe.keystore android/probe/build.sh OUT.apk
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=$(realpath -m "${1:-probe.apk}")
sdk=${ANDROID_SDK:-/opt/android/sdk}
ndk=$(ls -d "$sdk"/ndk/* | sort -V | tail -1)
bt=$(ls -d "$sdk"/build-tools/* | sort -V | tail -1)
jar=$(ls -d "$sdk"/platforms/android-* | sort -V | tail -1)/android.jar
cc="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang"
ks=${KEYSTORE:-$here/probe.keystore}
w=$(mktemp -d)
trap 'rm -rf "$w"' EXIT

mkdir -p "$w/apk/lib/arm64-v8a" "$w/classes"
flags="-O2 -Wall -Wl,-z,max-page-size=16384"
$cc $flags -shared -fPIC "$here/jni/probe.c" -o "$w/apk/lib/arm64-v8a/libprobe.so" -lEGL -lGLESv3 -ldl -llog
$cc $flags -shared -fPIC "$here/jni/plugin.c" -o "$w/apk/lib/arm64-v8a/libprobeplugin.so"
$cc $flags -fPIE -pie "$here/jni/helper_exe.c" -o "$w/apk/lib/arm64-v8a/libprobeexe.so"

javac -source 11 -target 11 -nowarn -classpath "$jar" -d "$w/classes" \
      $(find "$here/src" -name '*.java') 2>&1 | grep -v '^Picked up' || true
"$bt/d8" --min-api 31 --lib "$jar" --output "$w/apk" $(find "$w/classes" -name '*.class') 2>&1 | grep -v '^Picked up' || true
"$bt/aapt2" link -I "$jar" --manifest "$here/AndroidManifest.xml" -o "$w/base.apk"
(cd "$w/apk" && zip -q -r "$w/base.apk" classes.dex lib)
"$bt/zipalign" -f -P 16 4 "$w/base.apk" "$w/aligned.apk"
if [ ! -f "$ks" ]; then
  keytool -genkeypair -keystore "$ks" -storepass laststory -keypass laststory -alias probe \
          -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Last Story phone check" 2>&1 | grep -v '^Picked up' || true
fi
"$bt/apksigner" sign --ks "$ks" --ks-pass pass:laststory --ks-key-alias probe --out "$out" "$w/aligned.apk" 2>&1 | grep -v '^Picked up' || true
"$bt/apksigner" verify "$out" 2>&1 | grep -v '^Picked up' || true
echo "built $out"

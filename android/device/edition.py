"""Packaging contract for the on-device ARM64 edition. Also used on Windows."""
from pathlib import Path
import hashlib
import os
import re
import struct
import subprocess
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
VERSION, CODE = "0.5.2", 58
PACKAGE = "org.laststory.nativeport.wiikit.portable"
TEST_PACKAGE, TEST_LABEL = "org.laststory.nativeport.pacing052.portable", "The Last Story 0.5.2 Pacing"
PREVIEW_PACKAGE = "org.laststory.nativeport.undub.portable"
LABEL, PREVIEW_LABEL = "The Last Story Native", "The Last Story Undub"
BASENAME = f"The-Last-Story-Native-{VERSION}-arm64-v8a"
OUTPUT = ROOT / "build/android/device"
UNSIGNED = OUTPUT / (BASENAME + "-unsigned.apk")
LIB = "lib/arm64-v8a/"
WIIT = "assets/wiikit/"
LIBRARIES = {"lib" + name + ".so" for name in (
    "main", "SDL3", "rvzimport", "tlsgen", "tlsclang", "tlslld", "LLVM", "clang-cpp", "c++_shared",
    "python3.14", "tls_py_struct", "tls_py_bisect", "tls_pyzlib", "ffi", "iconv", "xml2-16", "z-1", "zstd-1")}
SCRIPTS = """wiikit/__init__.py wiikit/cw.py wiikit/dol.py wiikit/ppc.py wiikit/rso.py wiikit/runtime/hooks.txt
wiikit/recomp/__init__.py wiikit/recomp/__main__.py wiikit/recomp/discover.py wiikit/recomp/emit.py
wiikit/recomp/program.py tools/counters60.py tools/names-manual.tsv tools/names.py tools/speed60.py
tools/tls-hooks.txt tools/tls-resume.txt tools/cheats.py""".split()
RUNTIME = {Path(x).name for x in (HERE / "link.txt").read_text().split() if x.endswith(".cpp.o")}
HEADERS = (HERE / "ndk-headers.txt").read_text().splitlines()
NDK = {p: "sysroot/usr/lib/aarch64-linux-android/28/" + p for p in
       "crtbegin_so.o crtend_so.o libEGL.so libGLESv3.so libandroid.so libc.so libdl.so liblog.so libm.so".split()}
NDK.update({p: "sysroot/usr/lib/aarch64-linux-android/" + p for p in ("libc++_static.a", "libc++abi.a")})
NDK.update({p: "lib/clang/19/lib/linux/aarch64/" + p for p in ("libatomic.a", "libunwind.a")})
NDK["libclang_rt.builtins-aarch64-android.a"] = "lib/clang/19/lib/linux/libclang_rt.builtins-aarch64-android.a"
DATA = {LIB + f for f in LIBRARIES} | {"assets/" + p for p in ("notices.txt", "rvz-licenses.txt", "keys-confirm-a.txt")}
DATA |= {WIIT + f for f in SCRIPTS + ["static_symbols.py", "translate.py", "cc1.txt", "link.txt", "include/ppc.h", "python314.zip"]}
DATA |= {WIIT + "ld/" + f for f in RUNTIME | NDK.keys()} | {WIIT + "ndk/" + f for f in HEADERS}
RESOURCE = re.compile(r"res/(?:drawable|mipmap)(?:-[a-zA-Z0-9]+)*/[a-z0-9_]+\.(?:png|xml)")
SIGNATURE = re.compile(r"META-INF/(?:MANIFEST\.MF|[A-Za-z0-9_-]+\.(?:SF|RSA|DSA|EC))")


def require(test, reason):
    if not test:
        raise ValueError(reason)


def sha(path):
    with path.open("rb") as fp:
        return hashlib.file_digest(fp, "sha256").hexdigest()


def sdk_tools():
    sdk = os.getenv("ANDROID_HOME") or os.getenv("ANDROID_SDK_ROOT")
    if not sdk:
        raise SystemExit("Set ANDROID_HOME to your Android SDK.")
    return Path(sdk).resolve() / "build-tools/36.0.0"


def tool(name):
    suffix = ".bat" if name in ("apksigner", "d8") else ".exe"
    return sdk_tools() / (name + suffix if os.name == "nt" else name)


def apksigner():
    java = Path(os.environ["JAVA_HOME"]) / "bin" / ("java.exe" if os.name == "nt" else "java")
    return [java, "-jar", sdk_tools() / "lib/apksigner.jar"]


def check_elf(data, name):
    require(data[:6] == b"\x7fELF\x02\x01" and data[16:20] == b"\x03\x00\xb7\x00", "Invalid ARM64 ELF " + name)
    offset, = struct.unpack_from("<Q", data, 32)
    size, count = struct.unpack_from("<HH", data, 54)
    loads = 0
    for i in range(count):
        kind, _, physical, virtual, _, _, _, align = struct.unpack_from("<IIQQQQQQ", data, offset + i*size)
        if kind == 1:
            loads += 1
            require(align >= 16384 and (physical - virtual) % 16384 == 0, "Invalid 16 KiB alignment " + name)
    require(loads, "Missing load segments " + name)


def verify(apk, *, signed=False, undub_preview=False, motion_test=False):
    """Reject other variants, unknown payloads, or accidental private build inputs."""
    with zipfile.ZipFile(apk) as z:
        entries = set(z.namelist())
        require(len(entries) == len(z.infolist()) and not z.testzip(), "Duplicate or corrupt APK entries")
        needed = DATA | {"classes.dex", "AndroidManifest.xml", "resources.arsc"}
        require(needed <= entries, f"Missing APK entries {sorted(needed - entries)}")
        for p in entries - needed:
            require(RESOURCE.fullmatch(p) or (signed and SIGNATURE.fullmatch(p)), f"Unexpected APK entry {p}")
        for p in LIBRARIES:
            check_elf(z.read(LIB + p), p)
        notices = z.read("assets/notices.txt")
        for text in (b"GNU GENERAL PUBLIC LICENSE", b"GNU LESSER GENERAL PUBLIC LICENSE",
                     b"Samuele Voltan", b"SDL 3.2.24", b"Sam Lantinga", b"GNU libiconv",
                     b"CPython", b"Clang", b"LLD", b"libxml2", b"Android NDK r28c"):
            require(text in notices, f"Missing licence or attribution {text}")
        codec = z.read("assets/rvz-licenses.txt")
        require(all(t in codec for t in (b"Zstandard", b"bzip2", b"7-Zip", b"xdelta3", b"XZ Embedded")),
                "Missing decoder notices")
        require(b"Java_org_laststory_nativeport_UndubDelta_decode" in z.read(LIB + "librvzimport.so"),
                "Missing undub decoder")
        dex = z.read("classes.dex")
        for text in (b"wiikit-runtime.id", b"wiikit-objects-v1", b"nativePlayPaused", b"showPauseMenu",
                     b"assets/wiikit/", b"wiikit-build", b"AndroidKeyStore"):
            require(text in dex, f"Incomplete compiler or launcher {text}")
        require(b"declaration included in build" not in dex, "Compiler stub packaged")
        require(b"Java_org_laststory_nativeport_MainActivity_nativePlayPaused" in
                z.read(WIIT + "ld/entry.cpp.o"), "Missing pause bridge")
        require(len(RUNTIME) == 36 and len(HEADERS) == 309, "Check the runtime and header manifests")
    info = subprocess.check_output([tool("aapt2"), "dump", "badging", apk], encoding="utf-8")
    package, label = (PREVIEW_PACKAGE, PREVIEW_LABEL) if undub_preview else (PACKAGE, LABEL)
    if motion_test:
        package, label = TEST_PACKAGE, TEST_LABEL
    for expected in [f"package: name='{package}' versionCode='{CODE}' versionName='{VERSION}'",
                     f"application-label:'{label}'", "native-code: 'arm64-v8a'",
                     "launchable-activity: name='org.laststory.nativeport.ImportActivity'",
                     "minSdkVersion:'28'", "targetSdkVersion:'36'", "uses-gl-es: '0x30002'"]:
        require(expected in info, "Unexpected manifest. Expected " + expected)
    require("application-debuggable" not in info and
            re.findall(r"uses-permission: name='([^']+)'", info) == ["android.permission.VIBRATE"],
            "Unexpected debug flag or permissions")
    subprocess.run([tool("zipalign"), "-c", "-P", "16", "4", apk], check=True)
    if signed:
        report = subprocess.check_output([*apksigner(), "verify", "--verbose", "--print-certs", apk],
                                         encoding="utf-8")
        require("Number of signers: 1" in report and "android debug" not in report.lower(),
                "Use a dedicated release key")
        print(report.strip())
        return report

#!/usr/bin/env python3
"""Build an aligned unsigned ARM64 installer. No prior APK or game input is accepted."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

from edition import (HERE, ROOT, VERSION, PACKAGE, OUTPUT, UNSIGNED, WIIT, LIB, DATA,
                     PREVIEW_PACKAGE, PREVIEW_LABEL, LABEL, TEST_PACKAGE, TEST_LABEL,
                     SCRIPTS, RUNTIME, NDK, HEADERS, tool, sdk_tools, require, sha, verify)
from native_build import native, ANDROID, BUILD, STAGE
from build import call
from package_apk import notices
from tools.check_public_apk import check_symbols


def copy(src, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dest)


def runtime(payload, build, ndk, sdl):
    llvm = ndk / "toolchains/llvm/prebuilt/linux-x86_64"
    strip = llvm / "bin/llvm-strip"
    lib = payload / LIB
    base = payload / WIIT
    for item in ("libmain.so", "libSDL3.so", "librvzimport.so"):
        call(strip, "--strip-unneeded", "-o", lib / item, build / "lib" / item)
    check_symbols(subprocess.check_output([llvm / "bin/llvm-nm", "--dynamic", "--defined-only",
                                         "--format=posix", "--radix=x", lib / "libmain.so"], text=True))
    for item in SCRIPTS:
        copy(STAGE / item, base / item)
    for item in ("cc1.txt", "translate.py", "link.txt"):
        copy(HERE / item, base / item)
    copy(ANDROID / "static_symbols.py", base / "static_symbols.py")
    copy(STAGE / "wiikit/runtime/ppc.h", base / "include/ppc.h")
    for rel in HEADERS:
        require('..' not in Path(rel).parts and rel.startswith(("sysroot/usr/include/", "lib/clang/19/include/")),
                "Unexpected header " + rel)
        copy(llvm / rel, base / "ndk" / rel)
    for name, rel in NDK.items():
        copy(llvm / rel, base / "ld" / name)
    objects = [Path(x) for x in (build / "device-objects.txt").read_text().splitlines()]
    require({p.name for p in objects} == RUNTIME and len(objects) == len(RUNTIME), "Runtime link inventory changed")
    for obj in objects:
        require(obj.resolve().is_relative_to(build.resolve()), "Object outside device build")
        call(strip, "--strip-debug", "-o", base / "ld" / obj.name, obj)
    copy(ROOT / "config/keys-confirm-a.txt", payload / "assets/keys-confirm-a.txt")
    copy(BUILD / "rvz-codecs/NOTICES.txt", payload / "assets/rvz-licenses.txt")
    third = payload / "assets/toolchain-notices.txt"
    blocks = [(ROOT / f"licenses/android-{VERSION}.txt").read_bytes(), notices(sdl), third.read_bytes()]
    for n in ("NOTICE", "NOTICE.toolchain"):
        blocks += [f"Android NDK r28c · {n} (includes notices for components outside this package)".encode(),
                   (ndk / n).read_bytes()]
    (payload / "assets/notices.txt").write_bytes(b"\n\n".join(blocks))
    third.unlink()


def revisions(payload):
    # Include compiler policy in the object key. Only runtime-dependent changes
    # should relink the authenticated cache without recompiling the game.
    # These are cache format IDs. Keep them stable across compatible app updates.
    code = hashlib.sha256(b"wiikit-44/objects-v1")
    engine = hashlib.sha256(b"wiikit-44/runtime-v1")
    for name in sorted(DATA):
        if not name.startswith((WIIT, LIB)):
            continue
        runtime_only = name.startswith(WIIT + "ld/") or name == WIIT + "link.txt" or name in (
            LIB + "libtlslld.so", LIB + "libmain.so", LIB + "libSDL3.so", LIB + "librvzimport.so")
        h = engine if runtime_only else code
        h.update(name.encode("ascii") + b"\0" + bytes.fromhex(sha(payload / name)))
    engine.update(code.digest())
    return code.hexdigest(), engine.hexdigest()


def java_launcher(work, sdl, jar, payload):
    classes = work / "classes"
    classes.mkdir()
    variant = work / "BuildVariant.java"
    code, engine = revisions(payload)
    variant.write_text("package org.laststory.nativeport;\n"
                       "final class BuildVariant { static final boolean STATIC=true, DEVICE=true; "
                       f'static final String CODEGEN="{code}", RUNTIME="{engine}"; }}\n')
    sources = [variant]
    for directory in (HERE / "java", ANDROID / "java", sdl / "android-project/app/src/main/java/org/libsdl/app"):
        sources += sorted(directory.glob("*.java"))
    call(Path(os.environ["JAVA_HOME"]) / "bin/javac", "-encoding", "UTF-8", "-source", "8", "-target", "8",
         "-Xlint:-options", "-bootclasspath", os.pathsep.join(map(str,[sdk_tools()/"core-lambda-stubs.jar", jar])),
         "-d", classes, *sources)
    with zipfile.ZipFile(work / "launcher.jar", "w") as archive:
        for f in sorted(classes.rglob("*.class")):
            archive.write(f, f.relative_to(classes).as_posix())
    call(tool("d8"), "--min-api", "28", "--lib", jar, "--output", work, work / "launcher.jar")


def archive(work, payload, jar, undub_preview, motion_test=False):
    package, label = (PREVIEW_PACKAGE, PREVIEW_LABEL) if undub_preview else (PACKAGE, LABEL)
    if motion_test:
        package, label = TEST_PACKAGE, TEST_LABEL
    manifest = (ANDROID / "PortableManifest.xml").read_text()
    manifest = manifest.replace('android:label="TLS Portable"', f'android:label="{label}"')
    manifest = manifest.replace('glEsVersion="0x00030002" android:required="false"',
                                'glEsVersion="0x00030002" android:required="true"')
    require('android:extractNativeLibs="true"' in manifest, "Installed compiler must be extracted")
    xml = work / "AndroidManifest.xml"
    xml.write_text(manifest)
    call(tool("aapt2"), "compile", "--dir", ANDROID / "res", "-o", work / "resources.zip")
    call(tool("aapt2"), "link", "-I", jar, "--manifest", xml, "--rename-manifest-package", package,
         "-o", work / "base.apk", work / "resources.zip")
    actual = {p.relative_to(payload).as_posix() for p in payload.rglob("*") if p.is_file()}
    require(actual == DATA, f"Payload mismatch {sorted(actual ^ DATA)}")
    with zipfile.ZipFile(work / "base.apk", "a") as apk:
        for name in sorted(["classes.dex", *DATA]):
            src = work / name if name == "classes.dex" else payload / name
            require(not src.is_symlink() and src.stat().st_size, "Invalid build input " + name)
            info = zipfile.ZipInfo(name, (2009, 1, 1, 0, 0, 0))
            info.external_attr = 0o100644 << 16
            apk.writestr(info, src.read_bytes(), zipfile.ZIP_DEFLATED, compresslevel=6)
    result = work / "unsigned.apk"
    call(tool("zipalign"), "-f", "-P", "16", "4", work / "base.apk", result)
    verify(result, undub_preview=undub_preview, motion_test=motion_test)
    if motion_test:
        return result.replace(OUTPUT / f"LastStory-{VERSION}-Test-arm64-v8a-unsigned.apk")
    destination = OUTPUT / "Last-Story-Undub-Preview-unsigned.apk" if undub_preview else UNSIGNED
    return result.replace(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=BUILD / "device-downloads", help="Verified toolchain downloads")
    parser.add_argument("--offline", action="store_true", help="Require cached packages and SDL/RVZ source archives")
    parser.add_argument("--undub-preview", action="store_true",
                        help="Install separately from the public app for Japanese voice testing")
    parser.add_argument("--motion-test", "--shadow-test", "--restart-test", action="store_true",
                        help="Also build a separately installable interpolation refinements test variant")
    parser.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 2))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("Choose a positive --jobs value")
    cache = args.cache.resolve()
    os.chdir(ROOT)
    if sys.platform != "linux" or os.uname().machine != "x86_64" or sys.version_info < (3, 12):
        parser.error("Use Linux x86-64 or Ubuntu 24.04 under WSL2 with Python 3.12+")
    jar = sdk_tools().parents[1] / "platforms/android-36/android.jar"
    ndk = Path(os.getenv("ANDROID_NDK_HOME", jar.parents[2] / "ndk/28.2.13676358")).resolve()
    os.environ["ANDROID_NDK_HOME"] = str(ndk)
    if not os.getenv("JAVA_HOME") or not jar.is_file() or not tool("d8").is_file():
        parser.error("Set JAVA_HOME, install SDK 36 and Build Tools 36.0.0")
    if not (ndk / "source.properties").exists() or "28.2.13676358" not in (ndk / "source.properties").read_text():
        parser.error("Install Android NDK r28c (28.2.13676358)")
    if args.offline:
        from build import SDL
        from rvz_codecs import ARCHIVES
        for f in [SDL + ".tar.gz", *(url.rsplit("/", 1)[-1] for url, _ in ARCHIVES)]:
            require((ROOT / "build" / f).is_file(), "Missing offline archive " + f)
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="work-", dir=OUTPUT) as tmp:
        work = Path(tmp)
        payload = work / "payload"
        payload.mkdir()
        call(sys.executable, HERE / "toolchain/prepare.py", payload, "--cache", cache,
             *(["--offline"] if args.offline else []))
        call(sys.executable, HERE / "bridge/build.py", payload / LIB)
        build, sdl = native(ndk, args.jobs)
        runtime(payload, build, ndk, sdl)
        java_launcher(work, sdl, jar, payload)
        installer = archive(work, payload, jar, args.undub_preview)
        if args.motion_test:
            for name in ("base.apk", "resources.zip"):
                (work / name).unlink()
            test = archive(work, payload, jar, False, motion_test=True)
            print(f"Verified test variant {VERSION} · {sha(test)}  {test}")
    print(f"Verified unsigned {VERSION} · {sha(installer)}  {installer}")


if __name__ == "__main__":
    main()

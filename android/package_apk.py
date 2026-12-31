"""Package, align and sign an Android variant."""
import os
from pathlib import Path
import shutil
import subprocess
import zipfile
from xml.etree import ElementTree

HERE = Path(__file__).resolve().parent
PACKAGE = "org.laststory.nativeport"


def command(*args):
    subprocess.run([str(a) for a in args], check=True)


def app_id(portable, probe, public=False, release=False):
    if public:
        if not portable or not probe:
            raise ValueError("Public builds require the hybrid importer")
        return PACKAGE + (".android.portable" if release else ".preview.portable")
    if release:
        raise ValueError("Release signing requires --public")
    if portable and not probe:
        return PACKAGE + ".static.portable"
    return PACKAGE + (".portable" if portable else ".probe" if probe else "")


def release_signing():
    # Keep passphrases outside command lines and build logs.
    for name in ("TLS_KEYSTORE", "TLS_KEY_ALIAS", "TLS_STORE_PASS", "TLS_KEY_PASS"):
        if not os.environ.get(name):
            raise ValueError(f"Set {name} for release signing")
    key = Path(os.environ["TLS_KEYSTORE"]).expanduser().resolve()
    if not key.is_file() or key.is_relative_to(HERE.parent.resolve()):
        raise ValueError("Choose a keystore file outside this repository")
    return ["--ks", key, "--ks-key-alias", os.environ["TLS_KEY_ALIAS"],
            "--ks-pass", "env:TLS_STORE_PASS", "--key-pass", "env:TLS_KEY_PASS"]


def notices(sdl):
    files = [HERE.parent / "LICENSE", *sorted((HERE.parent / "licenses").glob("*-MIT.txt")),
             HERE / "native/bcdec/LICENSE", sdl / "LICENSE.txt"]
    return "\n\n".join(["The Last Story Native for Android · Unofficial port",
            "Based on https://github.com/thebradshaw/laststory-native",
            "Use the matching source archive supplied with this build.",
            "See rvz-licenses.txt for RVZ dependencies."] +
            [(("SDL 3.2.24 (zlib licence)" if p == files[-1] else
               "bcdec (MIT) by Sergii Kudlai" if p == files[-2] else p.name) + "\n"
              + p.read_text(encoding="utf-8")) for p in files]).encode("utf-8")


def package(sdk, ndk, sdl, build, abi, probe, portable=False, *, public=False, release=False):
    app = app_id(portable, probe, public, release)
    if public and abi != "arm64-v8a":
        raise ValueError("Only ARM64 passes the public package gate")
    signing = release_signing() if release else None
    tools = sdk / "build-tools/36.0.0"
    jar = sdk / "platforms/android-36/android.jar"
    java = Path(os.environ["JAVA_HOME"]) / "bin"
    java_tool = ".bat" if os.name == "nt" else ""
    d8 = tools / ("d8" + java_tool)
    signer = tools / ("apksigner" + java_tool)
    work = build / "apk"
    if work.exists():
        shutil.rmtree(work)
    classes = work / "classes"
    classes.mkdir(parents=True)
    sources = sorted((sdl / "android-project/app/src/main/java/org/libsdl/app").glob("*.java"))
    sources += sorted((HERE / "java").glob("*.java")) if portable else [HERE / "java" / name for name in ("MainActivity.java", "PauseMenu.java", "PauseNavigation.java", "GraphicsOptions.java", "TouchPad.java", "TouchOverlay.java", "SaveArchive.java", "RuntimeStamp.java")]
    variant = work / "BuildVariant.java"
    variant.write_text("package org.laststory.nativeport;\n"
                       "final class BuildVariant { static final String RUNTIME = \"static\"; static final boolean DEVICE = false;"
                       " static final boolean STATIC = "
                       + ("false" if probe else "true") + "; }\n", encoding="utf-8")
    sources += [variant, HERE / "device/stubs/AotIntegrity.java"]
    if portable:
        sources.extend([HERE / "device/stubs/WiiKitCompiler.java", HERE / "device/disabled/CachedCompiler.java"])
    command(java / "javac", "-encoding", "UTF-8", "-source", "8", "-target", "8", "-Xlint:-options",
            "-bootclasspath", str(tools / "core-lambda-stubs.jar") + os.pathsep + str(jar), "-d", classes, *sources)
    # Use a JAR to stay below command-line length limits on Windows.
    with zipfile.ZipFile(work / "app.jar", "w") as archive:
        for file in sorted(classes.rglob("*.class")):
            if file.name not in ("WiiKitCompiler.class", "AotIntegrity.class", "CachedCompiler.class"):
                archive.write(file, file.relative_to(classes).as_posix())
    command(d8, "--min-api", "28", "--lib", jar, "--output", work, work / "app.jar")
    manifest = (HERE / "AndroidManifest.xml").read_text(encoding="utf-8")
    if portable:
        manifest = (HERE / "PortableManifest.xml").read_text(encoding="utf-8")
        version = ElementTree.fromstring(manifest).attrib["{http://schemas.android.com/apk/res/android}versionName"]
        if not probe:
            manifest = manifest.replace('android:label="TLS Portable"', f'android:label="TLS Static {version}"')
            manifest = manifest.replace('glEsVersion="0x00030002" android:required="false"',
                                        'glEsVersion="0x00030002" android:required="true"')
        if public:
            label = "TLS Portable" if release else "TLS Preview"
            manifest = manifest.replace('android:label="TLS Portable"', f'android:label="{label}"')
            manifest = manifest.replace('glEsVersion="0x00030002" android:required="false"',
                                        'glEsVersion="0x00030002" android:required="true"')
    elif probe:
        manifest = manifest.replace('android:label="TLS Native"', 'android:label="TLS Probe"')
    else:
        manifest = manifest.replace('glEsVersion="0x00030002" android:required="false"',
                                    'glEsVersion="0x00030002" android:required="true"')
    (work / "AndroidManifest.xml").write_text(manifest, encoding="utf-8")
    raw, aligned = work / "base.apk", work / "aligned.apk"
    resources = []
    if portable:
        resources.append(work / "resources.zip")
        command(tools / "aapt2", "compile", "--dir", HERE / "res", "-o", resources[0])
    command(tools / "aapt2", "link", "-I", jar, "--manifest", work / "AndroidManifest.xml",
            "--rename-manifest-package", app, "-o", raw, *resources)
    llvm = next((ndk / "toolchains/llvm/prebuilt").glob("*/bin"))
    with zipfile.ZipFile(raw, "a") as apk:
        if portable:
            apk.writestr("assets/notices.txt", notices(sdl), zipfile.ZIP_DEFLATED)
            apk.write(HERE.parent / "config/keys-confirm-a.txt", "assets/keys-confirm-a.txt")
            apk.write(HERE.parent / "build/android/rvz-codecs/NOTICES.txt", "assets/rvz-licenses.txt")
        apk.write(work / "classes.dex", "classes.dex", zipfile.ZIP_DEFLATED)
        libs = ["libmain.so", "libSDL3.so"]
        if portable:
            libs.append("librvzimport.so")
        for name in libs:
            command(llvm / "llvm-strip", "--strip-unneeded", "-o", work / name, build / "lib" / name)
            apk.write(work / name, "lib/" + abi + "/" + name, zipfile.ZIP_STORED)
    command(tools / "zipalign", "-f", "-P", "16", "4", raw, aligned)
    if public:
        # Never sign a private input build with release credentials.
        from tools.check_public_apk import check_apk, find_nm
        check_apk(aligned, find_nm(ndk))
    key = HERE.parent / "build/android/debug.keystore"
    if not release and not key.exists():
        command(java / "keytool", "-genkeypair", "-keystore", key, "-alias", "local",
                "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
                "-storepass", "android", "-keypass", "android", "-dname", "CN=Local Android Debug")
    if portable:
        edition = ("Android" if release else "Preview") if public else ("Portable" if probe else "Static")
        prefix = f"TLS-{edition}-{version}-"
    else:
        prefix = "TLS-Probe-" if probe else "TLS-Private-"
    out = build / (prefix + abi + ".apk")
    candidate = work / "signed.apk"
    command(signer, "sign", *(signing or ["--ks", key, "--ks-pass", "pass:android"]),
            "--v4-signing-enabled", "false", "--out", candidate, aligned)
    command(signer, "verify", "--verbose", candidate)
    command(tools / "zipalign", "-c", "-P", "16", "4", candidate)
    if public:
        check_apk(candidate, find_nm(ndk))
    candidate.replace(out)
    print("Signed", out)
    return out

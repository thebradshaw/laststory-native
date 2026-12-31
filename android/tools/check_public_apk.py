#!/usr/bin/env python3
"""Check the content of a locally built ARM64 hybrid APK before sharing.

This catches unintended packaging and private builds. Verify the APK signature
and alignment separately. Run on a build from a clean source checkout.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tempfile
import zipfile

MAIN = "lib/arm64-v8a/libmain.so"
LIBS = {MAIN, "lib/arm64-v8a/libSDL3.so", "lib/arm64-v8a/librvzimport.so"}
REQUIRED = LIBS | {
    "AndroidManifest.xml", "resources.arsc", "classes.dex",
    "assets/keys-confirm-a.txt", "assets/rvz-licenses.txt", "assets/notices.txt",
}
# No raw resources, additional assets, nested archives or secondary dex files.
ICON = re.compile(r"res/(?:drawable|mipmap)(?:-[A-Za-z0-9]+)*/[a-z0-9_]+\.(?:png|webp|xml)")
SIGNING = re.compile(r"META-INF/(?:MANIFEST\.MF|[A-Za-z0-9_-]+\.(?:SF|RSA|DSA|EC))")


def find_nm(ndk):
    if not ndk:
        ndk = os.getenv("ANDROID_NDK_HOME") or os.getenv("ANDROID_NDK_ROOT")
        if not ndk and os.getenv("ANDROID_HOME"):
            ndk = Path(os.environ["ANDROID_HOME"]) / "ndk/28.2.13676358"
    if ndk:
        binary = "llvm-nm.exe" if os.name == "nt" else "llvm-nm"
        for path in Path(ndk).glob("toolchains/llvm/prebuilt/*/bin/" + binary):
            if path.is_file():
                return path.resolve()
    raise ValueError("NDK llvm-nm unavailable. Set ANDROID_NDK_HOME or pass --ndk.")


def check_symbols(output):
    # android/build.py generates one original four-instruction diagnostic for
    # hybrid builds. Private static builds also export its starting address,
    # so check the complete function list AND table sizes on the stripped ELF.
    sizes = {}
    for line in output.splitlines():
        name, kind, address, size = line.split()
        if name in sizes:
            raise ValueError(f"Duplicate dynamic symbol {name}")
        sizes[name] = int(size, 16)
    generated = [s for s in sizes if s.startswith("_Z10f_")]
    if generated != ["_Z10f_80004000R10PPCContext"]:
        raise ValueError(f"Expected only the synthetic diagnostic, found {len(generated)} translated functions")
    # AArch64 struct sizes for one dispatch slot and two empty sentinels.
    for name, size in (("g_ppc_funcs", 16), ("g_ppc_hooks", 32), ("g_ppc_symbols", 16)):
        if sizes.get(name) != size:
            raise ValueError(f"Missing or non-diagnostic table {name}")
    if not {"tls_portable", "_Z14tls_accelerateb", "SDL_main"} <= sizes.keys():
        raise ValueError("Missing hybrid runtime symbols")


def check_apk(path, nm):
    with zipfile.ZipFile(path) as z:
        seen = set()
        for entry in z.infolist():
            name = entry.filename
            if name in seen:
                raise ValueError(f"Duplicate APK entry {name!r}")
            if (entry.orig_filename != name or
                    not (name in REQUIRED or ICON.fullmatch(name) or SIGNING.fullmatch(name))):
                raise ValueError(f"Unexpected APK entry {entry.orig_filename!r}")
            if (not entry.file_size or entry.flag_bits & 1 or
                    stat.S_IFMT(entry.external_attr >> 16) not in (0, stat.S_IFREG)):
                raise ValueError(f"Invalid APK entry {name!r}")
            seen.add(name)
        missing = REQUIRED - seen
        if missing:
            raise ValueError("Missing APK entries " + ", ".join(sorted(missing)))
        bad = z.testzip()
        if bad:
            raise ValueError(f"Corrupt APK entry {bad!r}")
        for name in LIBS:
            with z.open(name) as source:
                header = source.read(20)
                # ELF64 little-endian, shared object, EM_AARCH64.
                if header[:7] != b"\x7fELF\x02\x01\x01" or header[16:20] != b"\x03\x00\xb7\x00":
                    raise ValueError(f"Expected ARM64 shared library in {name}")
        with tempfile.TemporaryDirectory() as temp:
            lib = Path(temp) / "libmain.so"
            with z.open(MAIN) as source, lib.open("wb") as dest:
                shutil.copyfileobj(source, dest)
            output = subprocess.check_output(
                [nm, "--dynamic", "--defined-only", "--format=posix", "--radix=x", lib], text=True)
            check_symbols(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apk", type=Path)
    parser.add_argument("--ndk", type=Path, help="Android NDK directory (default ANDROID_NDK_HOME)")
    args = parser.parse_args()
    try:
        check_apk(args.apk, find_nm(args.ndk))
    except (OSError, ValueError, subprocess.CalledProcessError, zipfile.BadZipFile, NotImplementedError) as exc:
        parser.exit(1, f"FAIL  Public APK check failed. {exc}\n")
    print("PASS  Public ARM64 hybrid inventory and diagnostic-only translation table")


if __name__ == "__main__":
    main()

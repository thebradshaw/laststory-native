#!/usr/bin/env python3
"""Build the 0.5.2 Android WiiKit launcher from C against the staged CPython 3.14 libraries."""
import argparse
import os
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
PYTHON = ("libpython3.14.so", "libtls_py_struct.so", "libtls_py_bisect.so", "libtls_pyzlib.so")


def build(lib_dir):
    lib_dir = Path(lib_dir).resolve()
    ndk = Path(os.environ["ANDROID_NDK_HOME"])
    cc = ndk / "toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android28-clang"
    out = lib_dir / "libtlsgen.so"
    # A PIE executable under lib/arm64-v8a lets Android's installer handle
    # extraction and execute permission. Using -l: keeps absolute paths out of
    # DT_NEEDED even for the extension modules without their own SONAME.
    subprocess.run([
        cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-fPIE", "-pie",
        "-fstack-protector-strong", "-D_FORTIFY_SOURCE=2", "-Wl,-z,now,-z,relro",
        "-Wl,-z,max-page-size=16384", "-Wl,--build-id=sha1", "-s",
        HERE / "generator.c", "-L" + str(lib_dir),
        *("-l:" + name for name in PYTHON), "-o", out,
    ], check=True)
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lib_dir", type=Path, help="Staged lib/arm64-v8a directory")
    build(parser.parse_args().lib_dir)

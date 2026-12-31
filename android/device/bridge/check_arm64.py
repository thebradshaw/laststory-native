#!/usr/bin/env python3
"""Optional Linux test of the actual Android binaries in a trusted local build.

Install qemu-user and dpkg. Set ANDROID_NDK_HOME to NDK r28c. Download the
Android 9 user-mode runtime package for this test, outside the repository.

    curl -fLO https://packages.termux.dev/apt/termux-main/pool/main/a/aosp-libs/aosp-libs_9.0.0-r76-5_aarch64.deb
    python3 android/device/bridge/check_arm64.py PATH_TO_LOCAL_APK aosp-libs_9.0.0-r76-5_aarch64.deb

QEMU user mode is not a sandbox. Only use your own trusted APK. This tests
the compiler pipeline with a synthetic probe. It does not run the app UI,
a retail game, graphics, device audio or Android Keystore.
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

from check import check

AOSP_SHA256 = "6370bfb9d02ff2d61a67e5384fb3d30707ba967bc0f871b5afc9ad8a0ea9b3ed"
HARNESS = """#include "funcs.h"
static uint8_t memory[16];
uint8_t *g_mem = memory;
uint32_t ppc_io_read(uint32_t, int) { __builtin_trap(); }
void ppc_io_write(uint32_t, uint32_t, int) { __builtin_trap(); }
int main() {
    PPCContext c{};
    c.r[3] = 4;
    c.r[4] = 8;
    for (uint32_t i = 0; i < 1024; ++i) {
        st32(4, i);
        f_80004000(c);
        if (ld32(4) != i || ld32(8) != i + 1 || c.r[5] != i + 1) return 1;
    }
    return 0;
}
"""


def verify(root, apk, runtime, qemu):
    if hashlib.sha256(runtime.read_bytes()).hexdigest() != AOSP_SHA256:
        raise SystemExit("Unexpected Android runtime archive")
    subprocess.run(["dpkg-deb", "-x", runtime, root / "aosp"], check=True)
    (root / "system").symlink_to(root / "aosp/data/data/com.termux/files/usr/opt/aosp")
    lib = root / "lib/arm64-v8a"
    stage = root / "assets/wiikit"
    with zipfile.ZipFile(apk) as files:
        for name in files.namelist():
            if name.startswith(("lib/arm64-v8a/", "assets/wiikit/")):
                files.extract(name, root)
    for tool in ("libtlsgen.so", "libtlsclang.so", "libtlslld.so"):
        (lib / tool).chmod(0o700)
    prefix = [qemu, "-L", root, "-E", f"LD_LIBRARY_PATH={lib}:{root}/system/lib64",
              "-E", f"TMPDIR={root}"]
    probe = root / "probe"
    probe.mkdir()
    check(stage, probe, [*prefix, lib / "libtlsgen.so"])

    def run(*args):
        subprocess.run([*prefix, *args], cwd=stage, check=True, timeout=180)

    flags = (stage / "cc1.txt").read_text().split()
    generated = probe / "generated"
    objects = []
    for src in sorted(generated.glob("*.cpp")):
        obj = src.with_suffix(".o")
        run(lib / "libtlsclang.so", *flags, src, "-o", obj)
        objects.append(obj)
    args = (stage / "link.txt").read_text().split()
    i = args.index("@GAME@")
    args[i:i+1] = objects
    linked = probe / "runtime.so"
    run(lib / "libtlslld.so", *args, "-L" + str(lib), "-o", linked)
    data = linked.read_bytes()
    if data[:6] != b"\x7fELF\x02\x01" or data[16:20] != b"\x03\x00\xb7\x00" or b"SDL_main\x00" not in data:
        raise RuntimeError("Expected a linked ARM64 runtime with SDL_main")
    print(f"PASS Clang and LLD linked {len(objects)} probe objects with the packaged runtime")

    # Exercise the generated code without the Android graphics stack. Use the
    # NDK to link a minimal console driver around the exact same ARM64 object.
    src = generated / "main.cpp"
    src.write_text(HARNESS)
    run(lib / "libtlsclang.so", *flags, src, "-o", probe / "main.o")
    tools = Path(os.environ["ANDROID_NDK_HOME"]) / "toolchains/llvm/prebuilt/linux-x86_64/bin"
    subprocess.run([tools / "aarch64-linux-android28-clang++", "-static-libstdc++",
                    probe / "main.o", generated / "recomp_000.o", "-o", probe / "main"], check=True)
    run(probe / "main")
    print("PASS 1024 ARM64 load, add and store cases")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("apk", type=Path)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("--qemu", default="qemu-aarch64")
    args = parser.parse_args()
    emulator = shutil.which(args.qemu)
    if not emulator:
        raise SystemExit("Install qemu-user or provide --qemu PATH")
    with tempfile.TemporaryDirectory(prefix="tls-arm64-") as tmp:
        verify(Path(tmp).resolve(), args.apk, args.runtime, Path(emulator).resolve())

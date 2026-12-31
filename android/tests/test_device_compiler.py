# SPDX-License-Identifier: GPL-3.0-only
# Android 0.45, 2026-12-30.
"""Exercise the on-device Java pipeline with synthetic inputs and stand-in ARM64 tools."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest
import zipfile


class DeviceCompilerTests(unittest.TestCase):
    @unittest.skipUnless(os.name == "posix" and shutil.which("javac") and shutil.which("java"),
                         "requires POSIX and a JDK")
    def test_pipeline(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="device compiler ") as folder:
            tmp = Path(folder)
            lib = tmp / "native tools"
            lib.mkdir()
            with zipfile.ZipFile(tmp / "installer.apk", "w") as zip:
                zip.writestr("assets/wiikit/cc1.txt", "-cc1\n-O1")
                zip.writestr("assets/wiikit/link.txt", "ld/runtime.o @GAME@ -lSDL3")
                zip.writestr("assets/wiikit/ld/runtime.o", "runtime")
            with zipfile.ZipFile(tmp / "update.apk", "w") as zip:
                zip.writestr("assets/wiikit/link.txt", "ld/updated.o @GAME@ -lSDL3")
                zip.writestr("assets/wiikit/ld/updated.o", "updated")
            with zipfile.ZipFile(tmp / "bad.apk", "w") as zip:
                zip.writestr("assets/wiikit/../escaped", "invalid")

            def tool(name, script):
                path = lib / ("libtls" + name + ".so")
                path.write_text('#!/bin/sh\nset -eu\n[ "$PWD" = "$TMPDIR" ]\n' + script)
                path.chmod(0o700)

            tool("gen", r"""
[ "$#" = 3 ] && [ -f "$1" ] && [ -f "$2" ] && [ "$3" = "$PWD/source" ] || exit 8
mkdir "$3"
i=0
while [ "$i" -lt 228 ]; do
    : > "$(printf '%s/recomp_%03d.cpp' "$3" "$i")"
    i=$((i + 1))
done
for name in table hooks rso; do : > "$3/$name.cpp"; done
""")
            tool("clang", r"""
[ "$#" = 5 ] && [ "$1" = "-cc1" ] && [ "$2" = "-O1" ] && [ "$4" = "-o" ] || exit 9
[ -f "$3" ] && [ "$3" = "source/${5%.o}.cpp" ] || exit 10
if [ -e "$LD_LIBRARY_PATH/fail" ] && [ "$5" = recomp_010.o ]; then
    echo "fixture compiler error" >&2
    exit 17
fi
echo "$5" > "$5"
""")
            tool("lld", r"""
[ "$#" = 236 ] || exit 11
case "$1" in
    ld/runtime.o) [ "$(cat "$1")" = runtime ] || exit 15 ;;
    ld/updated.o) [ "$(cat "$1")" = updated ] || exit 16 ;;
    *) exit 17 ;;
esac
shift
for name in $(cat "$LD_LIBRARY_PATH/order"); do
    [ "${1##*/}" = "$name" ] && [ -s "$1" ] || exit 12
    shift
done
[ "$1" = -lSDL3 ] && [ "$2" = "-L$LD_LIBRARY_PATH" ] && [ "$3" = -o ] || exit 13
[ "$4" = tls-wiikit26.so ] || exit 14
# A sparse file with ELF64, little-endian, ET_DYN, EM_AARCH64 header fields.
printf '\177ELF\002\001\000\000\000\000\000\000\000\000\000\000\003\000\267\000' > "$4"
dd if=/dev/zero of="$4" bs=1 count=1 seek=16777215 conv=notrunc 2>/dev/null
""")
            objects = ["recomp_%03d.o" % i for i in range(228)] + ["table.o", "hooks.o", "rso.o"]
            (lib / "order").write_text("\n".join(objects))
            compiler = root / "device/java"
            subprocess.run(["javac", "-encoding", "UTF-8", "-d", tmp,
                            compiler / "WiiKitCompiler.java", compiler / "AotIntegrity.java",
                            compiler / "GameObjectCache.java", compiler / "CachedCompiler.java",
                            root / "java/RvzImport.java", root / "tests/DeviceCompilerTest.java"],
                           check=True)
            subprocess.run(["java", "-ea", "-cp", tmp, "org.laststory.nativeport.DeviceCompilerTest",
                            tmp], check=True, timeout=90)

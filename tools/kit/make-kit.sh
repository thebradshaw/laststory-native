#!/usr/bin/env bash
# Makes the kit SETUP builds the game with, for a package: tools/kit/make-kit.sh windows|linux|macos OUT
#
# In it: the recompiler (Python), a Python to run it, clang and lld, the port's own parts compiled, and what they are
# linked with. Nothing of the game's: the recompiled code goes into none of it, and this checks that at its end.
#
# Needs: BUILD, a finished build of wiiboot for that system (docs/release.md); and in TC, unpacked:
#   windows: llvm-mingw 20240619 (ucrt, x86_64), Python 3.12's NuGet package
#   linux:   ziglang 0.13.0's wheel (its zig is clang and lld in one static program), python-build-standalone 3.12
#   macos:   ziglang 0.13.0's wheels, macOS arm64 one in zig-mac and the Linux one in zig (its lib/libc/darwin is
#            used), python-build-standalone 3.12 for aarch64-apple-darwin; ZIGLIBS, the libc++.a, libc++abi.a and
#            libcompiler_rt.a Zig made for aarch64-macos while building BUILD (docs/macos.md)
#   PROFILE: a clang profile of the recompiled functions (counts of how often code ran, by address), optional
set -euo pipefail
SYS=$1 OUT=$2
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
: "${BUILD:?}" "${TC:?}"
[ -e "$OUT" ] && { echo "$OUT is there already" >&2; exit 1; }
mkdir -p "$OUT"/{cc,lib,py,tools,wiikit/recomp,wiikit/runtime}

cp "$ROOT/tools/kit/build-game.py" "$OUT/"
cp "$ROOT"/tools/{names,region,speed60,counters60,cheats}.py "$ROOT"/tools/{names-manual.tsv,tls-hooks.txt,tls-resume.txt} "$OUT/tools/"
cp "$ROOT"/wiikit/*.py "$ROOT/wiikit/LICENSE" "$OUT/wiikit/"
cp "$ROOT"/wiikit/recomp/*.py "$OUT/wiikit/recomp/"
cp "$ROOT/wiikit/runtime/hooks.txt" "$OUT/wiikit/runtime/"

# What the port's parts are linked with: the linker's own list of what it read
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
if [ "$SYS" = macos ]; then
  # (Zig's own Mach-O linker has no --reproduce: the port's objects are those of the link line, not the game's)
  for o in $(cd "$BUILD" && ninja -t commands wiiboot | tail -1 | tr ' ' '\n' | grep -E '\.o$' | grep -v '/recomp\.dir/'); do cp "$BUILD/$o" "$OUT/lib/$(basename "$o")"; done
  cp "${ZIGLIBS:?}"/{libc++.a,libc++abi.a,libcompiler_rt.a} "$OUT/lib/"
else
link=$(cd "$BUILD" && ninja -t commands wiiboot | tail -1 | sed "s/^: && //; s/ && :\$//; s# -o wiiboot\(.exe\)\?# -o $W/out#; s/-Wl,--out-implib,[^ ]*//")
(cd "$BUILD" && eval "$link -Wl,--reproduce=$W/all.tar")
tar -C "$W" --strip-components=1 --exclude='*librecomp.a' -xf "$W/all.tar"
find "$W" -path "*/CMakeFiles/*" \( -name '*.o*' -o -name '*.res' \) -exec cp -t "$OUT/lib" {} +
find "$W/usr" "$W/home" "$W/lib"* -type f \( -name '*.a' -o -name '*.o' -o -name '*.so*' \) ! -path '*/CMakeFiles/*' ! -name 'libc.so' ! -name 'libm.so' -exec cp -t "$OUT/lib" {} + 2>/dev/null || true
fi
port=$(cd "$OUT/lib" && ls | grep -E '\.cpp\.o|\.res$' | sed 's#^#kit/lib/#')

# The header recompiled code uses, with the standard library's parts of it read in: no other header is needed
target=$(case $SYS in windows) echo x86_64-w64-mingw32;; macos) echo arm64-apple-macos11;; *) echo x86_64-linux-gnu;; esac)
if [ "$SYS" = macos ]; then                         # (with Zig's libc++ and macOS headers, as the port was compiled)
  "$TC"/zig/ziglang/zig c++ -target aarch64-macos.11.0 -std=gnu++20 -E -dD -P -w -x c++ "$ROOT/wiikit/runtime/ppc.h" -o "$OUT/lib/ppc.h"
else
  clang++ --target=$target ${SYSROOT:+--sysroot=$SYSROOT} -std=gnu++20 -E -dD -P -w -x c++ "$ROOT/wiikit/runtime/ppc.h" -o "$OUT/lib/ppc.h"
fi
sed -i '1i #pragma once\n#pragma GCC system_header\n// wiikit/runtime/ppc.h (MIT), and what it includes of libstdc++ and the C library (their licences: licenses/)' "$OUT/lib/ppc.h"
echo '// (in ppc.h)' > "$OUT/lib/cstddef"
{
  printf '%s\n' --target=$target --no-default-config -nostdinc -std=gnu++20 -w -O2 -Ikit/lib
  if [ -n "${PROFILE:-}" ]; then cp "$PROFILE" "$OUT/lib/play.profdata"; echo -fprofile-use=kit/lib/play.profdata; fi
  if [ "$SYS" = linux ]; then echo -fPIC; fi
} > "$OUT/lib/compile.txt"

if [ "$SYS" = windows ]; then
  { printf '%s\n' "-m i386pep --subsystem windows -Bstatic -s" kit/lib/crt2.o kit/lib/crtbegin.o -Lkit/lib GAME $port \
      "-lwinmm kit/lib/libSDL3.dll.a -lstdc++" --start-group \
      "-lmingw32 -lgcc -lgcc_eh -lmoldname -lmingwex -lmsvcrt -lpthread -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -luser32 -lkernel32" \
      --end-group kit/lib/crtend.o; } > "$OUT/lib/link.txt"
  B=$(ls -d "$TC"/llvm-mingw-*/bin)
  cp "$B"/{clang-18.exe,ld.lld.exe,libLLVM-18.dll,libclang-cpp.dll,libc++.dll,libunwind.dll} "$OUT/cc/"
  mv "$OUT/cc/clang-18.exe" "$OUT/cc/clang.exe"
  P="$TC/python-nuget/tools"
  cp "$P"/{python.exe,python312.dll,vcruntime140.dll,vcruntime140_1.dll,LICENSE.txt} "$OUT/py/"
  mkdir "$OUT/py/DLLs"
  cp "$P"/DLLs/_ctypes.pyd "$P"/DLLs/libffi-8.dll "$OUT/py/DLLs/"
  LIB="$P/Lib"
elif [ "$SYS" = macos ]; then
  # the arguments of "zig build-exe": SDL is bin/SDL3.framework, found beside the program
  { printf '%s\n' -target aarch64-macos.11.0 -fno-compiler-rt -fstrip GAME $port kit/lib/libc++.a kit/lib/libc++abi.a \
      kit/lib/libcompiler_rt.a -lSystem -Fbin "-framework SDL3" "-rpath @executable_path"; } > "$OUT/lib/link.txt"
  mkdir -p "$OUT"/cc/lib/std "$OUT"/cc/lib/libc/darwin
  cp "$TC"/zig-mac/ziglang/zig "$OUT/cc/"
  cp "$TC"/zig-mac/ziglang/LICENSE "$OUT/cc/LICENSE-zig.txt"
  touch "$OUT/cc/lib/std/std.zig"                  # (Zig looks for its library by this file; only these parts of it are used)
  cp "$TC"/zig-mac/ziglang/lib/libc/darwin/{libSystem.tbd,SDKSettings.json} "$OUT/cc/lib/libc/darwin/"
  mkdir -p "$OUT"/py/bin "$OUT"/py/lib/python3.12/lib-dynload
  cp "$TC"/python/bin/python3.12 "$OUT/py/bin/python3"
  cp "$TC"/python/lib/libpython3.12.dylib "$OUT/py/lib/"
  cp "$TC"/python/lib/python3.12/LICENSE.txt "$OUT/py/"
  LIB="$TC/python/lib/python3.12"
else
  { printf '%s\n' "-z relro --hash-style=gnu --eh-frame-hdr -m elf_x86_64 -pie -s -dynamic-linker /lib64/ld-linux-x86-64.so.2" \
      kit/lib/Scrt1.o kit/lib/crti.o kit/lib/crtbeginS.o -Lkit/lib GAME $port \
      kit/lib/libSDL3.a kit/lib/libstdc++.a kit/lib/libm.so.6 kit/lib/libmvec.so.1 kit/lib/libgcc.a kit/lib/libgcc_eh.a kit/lib/libc.so.6 \
      kit/lib/libc_nonshared.a "--as-needed kit/lib/ld-linux-x86-64.so.2 --no-as-needed" kit/lib/libgcc.a kit/lib/libgcc_eh.a kit/lib/crtendS.o kit/lib/crtn.o; } > "$OUT/lib/link.txt"
  cp "$TC"/zig/ziglang/zig "$OUT/cc/"
  cp "$TC"/zig/ziglang/LICENSE "$OUT/cc/LICENSE-zig.txt"
  mkdir -p "$OUT"/py/bin "$OUT"/py/lib
  cp "$TC"/python/bin/python3.12 "$OUT/py/bin/python3"
  cp "$TC"/python/lib/libpython3.12.so.1.0 "$OUT/py/lib/"
  cp "$TC"/python/lib/python3.12/LICENSE.txt "$OUT/py/"
  mkdir -p "$OUT/py/lib/python3.12/lib-dynload"
  LIB="$TC/python/lib/python3.12"
fi
# Python's library, without what no script here could want
python3 - "$LIB" "$OUT" "$SYS" <<'P'
import os, shutil, sys, zipfile
lib, out, system = sys.argv[1:]
skip = {"test", "idlelib", "tkinter", "turtledemo", "ensurepip", "site-packages", "pydoc_data", "lib2to3", "venv", "__pycache__", "unittest",
        "distutils", "sqlite3", "curses", "dbm", "wsgiref", "xmlrpc", "asyncio", "lib-dynload"}
z = zipfile.ZipFile(out + "/py/python312.zip", "w", zipfile.ZIP_DEFLATED) if system == "windows" else None
for here, dirs, files in os.walk(lib):
    dirs[:] = [d for d in dirs if d not in skip and not d.startswith("config-")]
    for x in files:
        if x.endswith(".py"):
            p = os.path.join(here, x)
            name = os.path.relpath(p, lib)
            if z:
                z.write(p, name)
            else:
                to = os.path.join(out, "py/lib/python3.12", name)
                os.makedirs(os.path.dirname(to), exist_ok=True)
                shutil.copyfile(p, to)
if z:
    z.close()
    open(out + "/py/python312._pth", "w").write("python312.zip\nDLLs\n")
P
find "$OUT" -name __pycache__ -prune -exec rm -rf {} +
# Nothing of the game's: no recompiled function is defined in what was compiled
n=$({ llvm-nm-18 --defined-only "$OUT"/lib/*.cpp.o* 2>/dev/null || llvm-nm --defined-only "$OUT"/lib/*.cpp.o* 2>/dev/null || true; } | grep -cE '_Z(10f_|13orig_)[0-9A-F]{8}' || true)
[ "$n" = 0 ] || { echo "recompiled code in the kit: $n functions" >&2; exit 1; }
# By this SETUP knows whether a program was built with this kit
sum=$(cd "$OUT" && find build-game.py lib tools wiikit -type f | LC_ALL=C sort | xargs sha256sum | sha256sum | cut -c1-12)
echo "${VERSION:-1.2} $sum" > "$OUT/version.txt"
du -sh "$OUT"

#!/usr/bin/env bash
# GNU libiconv 1.19.1, from the unmodified release in vendor/. Linux x86-64.
# Run inside the unpacked source directory. Only the LGPL shared library is built.
set -euo pipefail
export PATH="${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to the NDK r28c directory}/toolchains/llvm/prebuilt/linux-x86_64/bin:$PATH"
export CC=aarch64-linux-android28-clang AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export STRIP=llvm-strip LD=ld.lld OBJDUMP=llvm-objdump
export CFLAGS="-O2 -fPIC -ffunction-sections -fdata-sections"
export LDFLAGS="-Wl,-z,max-page-size=16384,-z,relro,-z,now,--gc-sections,--build-id=sha1"
unset CPATH LIBRARY_PATH CMAKE_PREFIX_PATH PKG_CONFIG_PATH CPPFLAGS C_INCLUDE_PATH
./configure --host=aarch64-linux-android --build=x86_64-linux-gnu --prefix=/usr \
    --enable-extra-encodings --enable-shared --disable-static --disable-nls \
    --disable-rpath --disable-dependency-tracking
cp libcharset/include/localcharset.h lib/localcharset.h
make -j3 -C lib iconv.lo localcharset.lo compat.lo
# Android's package manager requires an unversioned .so name.
"$CC" -shared $LDFLAGS -Wl,-soname,libiconv.so,--no-undefined -o libiconv.so \
    lib/.libs/{iconv,localcharset,compat}.o
llvm-strip --strip-unneeded libiconv.so

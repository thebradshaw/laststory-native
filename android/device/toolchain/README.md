# ARM64 tools for on-device compilation

The 0.47 installer builds from this checkout, the Android SDK and NDK, and pinned upstream dependencies. It needs neither an older APK nor a game image. The app later compiles the player's own game on the device. No network connection is needed on the device.

## Build inputs

Run [the installer builder](../build_device.py) from the repository root on Linux x86-64 or Ubuntu under WSL2. The dependency stage needs Python 3.12 or newer, Bash, GNU Make, `dpkg-deb` from `dpkg`, and Android NDK r28c. Keep the checkout and NDK on the Linux filesystem. Set `ANDROID_NDK_HOME` when running the dependency stage by itself.

```sh
python3 android/device/build_device.py
```

The default cache is `build/android/device-downloads/`. To inspect and test just the third-party stage, run

```sh
python3 android/device/toolchain/prepare.py build/compiler-stage --fetch-only
python3 android/device/toolchain/prepare.py build/compiler-stage --offline
```

Ten downloads take about 83 MiB. Keep a private copy of this cache for later builds. Termux package mirrors can retire older versions. A replacement mirror may supply the identical files under the same names in the cache. The builder checks each SHA-256 digest, including previously downloaded files. For a fully offline installer build, also cache the SDL and RVZ decoder archives described by the Android build scripts. The `--cache` argument names the compiler cache only.

[lock.json](lock.json) lists the exact upstream files and hashes. [prepare.py](prepare.py) reads only the listed binaries and notices from the Debian archives, without installing packages or executing maintainer scripts. The code adjusts ELF run paths to `$ORIGIN`, changes the versioned names of three libraries and their references to match Android packaging rules, and checks the resulting files. No third-party executable comes from a game or a preview installer.

## Contents and licences

| Input | Files used | Licence and notice |
| --- | --- | --- |
| Termux Clang, LLVM and LLD 21.1.8-3 | Clang and LLD renamed to `libtlsclang.so` and `libtlslld.so`, plus `libclang-cpp.so` and `libLLVM.so` | Apache 2.0 with LLVM exceptions. LLVM's packaged notice and the [Clang](licenses/clang-license.txt) and [LLD](licenses/lld-license.txt) notices are included. |
| Termux libc++ 30 | `libc++_shared.so` | NCSA notice supplied through Termux's licence package and the [LLVM libc++ notice](licenses/libcxx-license.txt). |
| Termux libffi 3.8.3 and libxml2 2.15.4-1 | `libffi.so` and `libxml2-16.so` | Packaged permissive notices and the [file-specific libxml2 notices](licenses/libxml2-extra.txt) for `dict.c`, `list.c` and `timsort.h`. |
| Termux zlib 1.4 and Zstandard 1.6.0 | `libz-1.so` and `libzstd-1.so` | zlib notice from its package. For dual-licensed Zstandard this distribution uses the [BSD option](licenses/zstd-license.txt). |
| Official CPython 3.14.5 for Android ARM64 | `libpython3.14.so`, the renamed `_bisect`, `_struct` and `zlib` extensions, and 312 Python sources in a deterministic uncompressed ZIP | CPython's full packaged `LICENSE.txt`, including PSF and bundled notices. |
| GNU libiconv 1.19.1 | `libiconv.so`, built from the accompanying source for libxml2 | [GNU LGPL 2.1 or later](licenses/libiconv-LGPL-2.1.txt). Only the shared library is packaged. |

The compiler toolchain uses standard upstream **binary dependencies**. The project builds its Android application, translator bridge and runtime from source. It does not rebuild the LLVM compiler suite or the Python interpreter. The [Termux recipes](https://github.com/termux/termux-packages), [LLVM sources](https://github.com/llvm/llvm-project/tree/llvmorg-21.1.8) and [CPython source archive](https://www.python.org/ftp/python/3.14.5/Python-3.14.5.tar.xz) provide additional background. The separate Android build supplies SDL, WiiKit, NDK inputs and RVZ codecs.

The dependency stage combines [the packaging notice](NOTICE.txt), input URLs and hashes, and licence texts into `assets/toolchain-notices.txt`. The installer builder incorporates that text into the APK's `assets/notices.txt`. Keep this file and `assets/rvz-licenses.txt` in the APK.

## GNU libiconv source and replacement

The unmodified [GNU source archive](vendor/libiconv-1.19.1.tar.gz) is included in this source tree. The version, hash and upstream URL are recorded in the lock file. [iconv.sh](iconv.sh) configures the archive for Android API 28, enables extra encodings and builds only the three library translation units. It links an unversioned `libiconv.so` with 16 KiB load-segment alignment. Nothing from the Termux libiconv package is used. The app's libxml2 dependency dynamically links this library.

To rebuild or modify the library independently, using a fresh working directory under the repository root, run

```sh
directory="$PWD/android/device/toolchain"
mkdir -p build/iconv-work
tar -xzf "$directory/vendor/libiconv-1.19.1.tar.gz" -C build/iconv-work
cd build/iconv-work/libiconv-1.19.1
# Make any source changes here, then build the shared library.
bash "$directory/iconv.sh"
```

For a modified installer, repack the edited tree as a replacement tarball with the same top-level directory, update its SHA-256 in your local `lock.json`, and rebuild and sign the installer with your own key. Retain notices, identify any changes and keep the Android ABI and the libiconv functions used by libxml2 compatible. A different signing key usually requires a separate install. Back up existing saves before changing installations.

When distributing an installer, make the matching complete project source, including this directory and any modifications, available with the binary. Publish the source snapshot and build instructions alongside the APK. The internal download cache may contain extra files and programs outside this release. Do not publish it as the source package.

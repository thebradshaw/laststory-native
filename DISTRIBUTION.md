# Distributing the Android port

**Modified for Android on 30 December 2026 · 0.5.2**

This port adapts [thebradshaw/laststory-native](https://github.com/thebradshaw/laststory-native/tree/6d0d6e52b1106e3023b72117ee125711361c5a50) by Vibe Slop Studios and contributors. Changes include the launcher, file import, on-device compilation, OpenGL ES renderer, presentation timing, interpolation, controls, save transfer, benchmarks and audio output. This is an unofficial, independent project.

Version 0.5.2 adds a game language selector, refines frame pacing during camera pans, reduces repeated graphics state changes and makes detailed shadow recording opt-in. Players supply their own game, voice patch and textures.

## Release identity

The release uses the signed 0.5.2 installer tested on the AYN Odin 3 (version code 58). Its [embedded notice](licenses/android-0.5.2.txt) still says “test build” and describes applying a patch to v0.49.3. The [v0.5.2 source archive](https://github.com/JS-linger/last_story_android_port/archive/refs/tags/v0.5.2.zip) includes the complete source and build scripts. No separate patch or signing kit is required.

The signed APK has SHA-256 `fbce5ea5f6c72b7ff07d9a1fc02c55ececd87afb183c9c9efa326ee746f98b92`. See [SIGNING.md](SIGNING.md) for the distinct unsigned build hash and public signing certificate.

## Code and notices

| Component | Terms and location |
| --- | --- |
| Upstream PC port and Android additions | [GNU GPL version 3](LICENSE) and [Android modification notice](licenses/android-0.5.2.txt) |
| Samuele Voltan’s pc-thelaststory and WiiKit | Original [game layer](licenses/pc-thelaststory-MIT.txt) and [WiiKit](licenses/wiikit-MIT.txt) MIT notices |
| FidelityFX Super Resolution | [AMD MIT notice](licenses/fidelityfx-fsr-MIT.txt) |
| SDL 3.2.24 and RVZ decoding | SDL's zlib licence from its source archive. Zstandard under BSD terms, bzip2 under its licence and public-domain LZMA decoders. See [RVZ notices](licenses/rvz-codecs.txt) and the four source archives in build/. |
| UNDUB patch decoder | xdelta3 under Apache 2.0 and XZ Embedded under 0BSD. See [decoder sources and notices](android/undub/README.md#offline-decoder-sources). |
| DDS decompression | [bcdec by Sergii Kudlai](android/native/bcdec/LICENSE), used under the MIT licence. |
| Android toolchain | The installer includes the relevant NDK distribution notices from r28c. Android SDK and NDK installations remain separate build prerequisites. |
| LLVM, Clang, LLD, libc++, CPython, libxml2, libffi, zlib and Zstandard | See [package origins and modifications](android/device/toolchain/NOTICE.txt), [pinned inputs](android/device/toolchain/lock.json) and [compiler dependency instructions](android/device/toolchain/README.md). The builder merges third-party notices with the app notices. |
| GNU libiconv 1.19.1 | Dynamically linked under [LGPL 2.1 or later](android/device/toolchain/licenses/libiconv-LGPL-2.1.txt). The matching [source archive](android/device/toolchain/vendor/libiconv-1.19.1.tar.gz) and [replacement instructions](android/device/toolchain/README.md#gnu-libiconv-source-and-replacement) are included. No iconv command-line program is distributed. |

The launcher can export the full notices via **Save licences**. The APK stores them under `assets/notices.txt` and `assets/rvz-licenses.txt`. The project licence does not change the licences of separately distributed dependencies or confer any rights to the retail game.

## Release procedure

- Preserve existing copyright and licence text, include dated notices of further changes and make the exact corresponding source freely accessible next to the signed binary. This includes scripts controlling compilation and installation. GitHub’s automatic source archive for v0.5.2 includes the source and scripts for the Android compiler integration. It acquires pinned third-party development tools separately.
- Ensure recipients can modify the library and rebuild, relink and install their own versions using their own signing keys. Retain the libiconv sources and LGPL notice. Do not impose additional restrictions on modification or reverse engineering for debugging such modifications.
- Create the release tag at the commit used to build the signed APK. Check that GitHub’s **Source code (zip)** includes the four dependency archives in `build/`, the GNU tarball under `android/device/toolchain/vendor/`, `android/undub/decoders.tar.xz` and the vendored decoder under `android/native/bcdec/`. Upload only the signed APK and its SHA-256 checksum.
- The [signing guide](SIGNING.md) covers key creation, upgrade identity and checksums. Use the separate on-device installer builder. The developer-only static build can contain translated game code and must remain private.
- The launcher and source distribution require the player to supply the supported game. This project has no affiliation with or endorsement from the rights holders. Review applicable distribution and trademark requirements for the intended channel.

References include [GPLv3 sections 1, 5 and 6](https://opensource.org/license/gpl-3.0) and [LGPL 2.1 sections 4 and 6](https://opensource.org/license/lgpl-2-1). This checklist records the project's distribution choices and does not provide legal clearance.

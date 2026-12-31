# Android (exploring)

Plan: the Claude Doc "The Last Story on Android: plan". Phase 1 is a phone check, `android/probe/`: a small app
with no game code that answers what the port depends on, on a real phone (Pixel 9a first).

- May the app start a program it ships (the compiler, as `lib*.so` in the APK) and load a library it wrote itself
  (the game)? Also tried: loading from a memory file, and code made in memory.
- The 4 GB reservation `wiikit/runtime/mem.cpp` makes, and the page size (Android 15 devices can use 16 KB pages;
  every native part is linked with `-z max-page-size=16384`).
- OpenGL ES and Vulkan: versions, and the features the renderer uses on PCs (dual-source blending, logic
  operations, clip control, depth clamp, BC textures, framebuffer fetch).
- Processor: one core of each speed on a workload shaped like the recompiled game, and a 3 minute heat test on
  the fast core. Screen modes, heat headroom, performance hints, pads.

Build (no Gradle): `ANDROID_SDK=/opt/android/sdk KEYSTORE=probe.keystore android/probe/build.sh out.apk`. It
needs the NDK, build-tools and a platform (`sdkmanager "ndk;30.0.16248370" "build-tools;36.0.0"
"platforms;android-36"`, from dl.google.com) and a JDK. The test key is kept outside the repository so that new
builds install over old ones.

`android/probe/jni/pcbench.c` is the PC twin of the processor test (the same `bench.h`), for comparing a phone
with the ROG Ally: `clang --target=x86_64-w64-mingw32 -O2 -fuse-ld=lld android/probe/jni/pcbench.c -o pcbench.exe -ladvapi32`.

## Pixel 9a, phone check 1 (2026-12-27)

Android 17, Tensor G4, 8 GB, 1080x2424 at 60 or 120 Hz, 4 KB pages.

- Code: starting a program shipped in the APK works; from app storage refused (as expected); loading a library
  the app wrote, loading from a memory file and code made in memory all work. Building the game on the phone is
  possible.
- 4 GB reservation works.
- OpenGL ES 3.2 (Mali-G715, r54p3): no dual-source blending, no depth clamp, no S3TC or BPTC; has clip control,
  buffer storage, framebuffer fetch, ASTC.
- Vulkan 1.4: dualSrcBlend, logicOp, depthClamp, graphics pipeline library, pipeline binary, dynamic
  rendering local read, rasterization order access, display timing. No BC textures, no shaderClipDistance.
  So: the Android renderer is Vulkan, and textures the PC sends as S3TC/BC go as RGBA8 or ASTC.
- Processor test (rounds/ms): 1.95 GHz x4 33,947; 2.60 GHz x3 46,423; 3.10 GHz x1 71,527. One fast core only.
  (This container's x86 core, for scale: about 42,000.)

## Pixel 9a, phone check 2 (2026-12-31)

Same results as check 1. Processor: 32,073 / 50,568 / 75,763 rounds/ms. Heat test, fast core flat out for 3 minutes:
the clock stayed at 3105 MHz throughout, 69,000 to 73,000 rounds/ms (97% of the cool speed at the end), heat
status 0, headroom 0.42 to 0.53. One busy core doesn't warm the phone much; the game will also load the graphics
chip and the other cores, so phase 3 measures heat again in play.

## Based on JS-linger's Android port (2026-12-31)

Chris decided the Android version is based on [JS-linger's port](https://github.com/JS-linger/last_story_android_port)
(GPLv3, built on this repository at 6d0d6e5; credit and a link back asked for). Commit b2583d2 brings in its
0.5.2 additions only: `android/` (beside `android/probe/`), its licences and signing notes, and its guarded changes to
`tools/tls.cpp` and `tools/natives.cpp`. Its own front page: `docs/android-js-linger-readme.md`.

Its renderer is OpenGL ES 3.2: dual-source blending becomes single-source and colour logic operations become
NOOP or COPY (`android/native/gles.h`, `android/wiikit.patch`); it needs `GL_EXT_buffer_storage`. All of that
the Pixel 9a has, so no Vulkan for now. Its importer takes an RVZ or an extracted folder, not WBFS.

Build (needs NDK r28c `ndk;28.2.13676358`, SDK 36, build-tools 36.0.0, `JAVA_HOME`; downloads from
packages.termux.dev, www.python.org, sourceware.org, www.7-zip.org and github.com):

    python3 android/device/build_device.py --jobs 4

The result here was byte-identical to its own 0.5.2 build (sha256 c99a2219…). Test builds for Chris are signed
with the phone check's test key, package `org.laststory.nativeport`, so they don't install over JS-linger's
signed release, and vice versa.

## On the current PC code (2026-12-31)

JS-linger's patches were made against `patches/wiikit-local.patch` as of 1.1. Main has moved on (save states, HDR,
the exit menu, notices, cheats, joined strips, kept materials and samplers, the PC's own take on JS-linger's motion
ideas), so the 22 Android patches were rebased onto it (a git rebase of one commit per patch; conflicts by hand).
The rules used:

- The staged wiikit (`build/android/stage/wiikit`) is only the Android build's, so PC behaviour can't change.
- Motion and in-between frames on Android stay JS-linger's (motion, pose, continuity, attachment, weapon, shadow
  and material patches win); the PC's straight bones, `moves_on` and flat shadow casters are left out there
  (`straight` is 0 in `mtx_halfway`).
- Everything else of main's comes along. Desktop-only parts are behind `#ifndef TLS_PORTABLE`: the HDR window, the
  black-picture context test, the threaded shader load.
- The device link (`android/device/link.txt`) gained state, notice, cheats and exitmenu; the translation on the
  phone passes `--resume tools/tls-resume.txt` and runs `tools/cheats.py` (US addresses as they are: the importer
  only takes SLSEXJ).

Checked here: `android/tests/source.sh` (111 tests), the host renderer tests (render_options, pose_stream,
presenter, interpolation, gameplay_trace, trace_scenes, shader_warmup, gles_stream, motion_log, motion_replay,
freeze, play_pause), and `android/device/bridge/check_arm64.py` under QEMU. Not checked: the real game on a phone.

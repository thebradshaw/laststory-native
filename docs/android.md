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

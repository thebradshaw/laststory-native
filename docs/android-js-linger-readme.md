<img src="android/res/drawable-nodpi/tls_emblem.png" alt="Sword and crescent emblem" width="90" align="right">

# The Last Story Native for Android

**Unofficial Android port · ARM64**

Android port, renderer improvements and frame pacing by [JS-linger](https://github.com/JS-linger).

Run *The Last Story* natively on an Android phone or handheld. The app compiles the game on your device. Setup and play work offline without a PC.

**You need your own US Wii copy of the game.** Neither the APK nor the source ZIP includes the game, its assets or a precompiled translation of its executable.

**New in v0.5.2** · Choose English, French or Spanish under [Settings → Game language](#game-language). [Smooth 60](android/device/PACING052.md) spaces frames more evenly during long camera pans.

**[Download the signed ARM64 APK](https://github.com/JS-linger/last_story_android_port/releases/download/v0.5.2/The-Last-Story-Native-0.5.2-arm64-v8a.apk)** · [SHA-256](https://github.com/JS-linger/last_story_android_port/releases/download/v0.5.2/The-Last-Story-Native-0.5.2-arm64-v8a.apk.sha256) · [Release notes](https://github.com/JS-linger/last_story_android_port/releases/tag/v0.5.2)

[Smooth 60](#smooth-60) · [Getting started](#getting-started) · [Game language](#game-language) · [Japanese voices](#japanese-voices-undub) · [HD textures](#hd-textures) · [Device testing](#device-testing) · [Controls and saves](#controls-and-saves) · [Developer guide](#developer-guide)

## Built on the PC port

The native runtime, renderer and frame interpolation come from **[thebradshaw/laststory-native](https://github.com/thebradshaw/laststory-native)** by **Vibe Slop Studios** and its contributors. See their repository for desktop releases and development history.

Special thanks to **Samuele Voltan** for [pc-thelaststory](https://github.com/vs-sr-dev/pc-thelaststory), which supplied the game layer, function names and hooks, and [WiiKit](https://github.com/vs-sr-dev/wiikit), the Wii recompilation toolkit and runtime.

Modified for Android on 30 December 2026. Distributed under [GNU GPL v3](LICENSE).

## Smooth 60

Smooth 60 builds on the PC renderer’s frame interpolation. It keeps the game at **30 updates per second** and draws an extra frame between updates to target **60 FPS**.

The Android port adds adaptive frame pacing and improves GPU scheduling to deliver frames more evenly. It also corrects how the renderer tracks fast movement, character joints and equipment. Several fixes address [interpolation errors present in the PC revision used for this port](android/device/MOTION-032.md).

**Sword** — Follow the bright edge of the blade. It jumps and pauses on the left. On the right, it rises more evenly.

![The blade rises in abrupt steps with baseline interpolation on the left and more evenly with the Android fixes on the right.](docs/smooth-60/sword-interpolation.webp)

**Hilt** — On the left, the fingers lift off the grip every other frame. On the right, they stay wrapped around it.

![The hand lifts off the hilt with baseline interpolation on the left and stays on it with the Android fixes on the right.](docs/smooth-60/hilt-interpolation.webp)

*Each loop shows consecutive frames from two development recordings of the vault, aligned by pose and played in slow motion.*

The **1080p+ / 60** preset selects Smooth 60. **Use regular Play to keep your progress.** The separate [Test Native 60](android/README.md#test-native-60) experiment uses temporary saves.

[How the interpolation fixes work](#interpolation-fixes-and-tests) · [Compare motion modes](#comparing-motion-modes)

## Getting started

**Updating an existing installation?** Install the newer signed APK over **The Last Story Native**. Keep your app data to preserve your game, saves and settings. Wait for **Play** while the launcher links the new runtime with your [cached ARM64 code](android/device/README.md#arm64-cache). A missing or invalid cache can trigger a full compile.

### First installation

- **Device** — 64-bit ARM, Android 9 or newer and OpenGL ES 3.2.
- **Storage** — About 6 GB of free internal storage in addition to your RVZ.
- **Game** — An RVZ of the unmodified US Wii release, disc ID `SLSEXJ`.

1. Install a signed **The Last Story Native** APK. For source builds or unsigned installers, see [Building and signing](SIGNING.md).
2. Tap **Choose RVZ** and select your file from internal storage or a microSD card. Copy cloud files to the device first. The file picker must support random access.
3. **Keep the launcher open** while it checks the disc and executable, extracts the files and compiles the game. The first launch takes longer.
4. For the tested setup, choose **Settings → Graphics → 1080p+ / 60 → Save**, then tap **Play**.

You can also **Choose folder** for a complete extraction containing `sys/`, `files/`, `ticket.bin` and `tmd.bin`. Raw ISO, WBFS, WIA and ZIP files are unsupported.

### What happens on your device

WiiKit translates the game’s PowerPC code to C++. The bundled Clang 21 compiler generates ARM64 code and LLD links it with the Android runtime. The app keeps the extracted files, compiled library and saves in private storage. Your RVZ stays untouched.

The app reuses the compiled library on later launches. Compatible updates can relink cached objects. A change to the compiler or game inputs can require a full rebuild.

## Game language

In the launcher, open **Settings → Game language**, choose **English**, **Français** or **Español**, then select **Save**. The game uses that Wii language setting on the next launch. English is the default. Switching text language keeps your existing import and saves and requires no recompilation.

The launcher remains in English. Voice selection is separate. The optional Japanese voice patch changes some text, so check the original voices first if a translation looks unexpected.

## Japanese voices (UNDUB)

English voices are the default. The Japanese voice patch also changes some character names. Both voice options use the same regular saves.

1. Once **Play** is available, open **Settings → Japanese voices → Choose folder**.
2. Select your unpacked **UNDUB v1.2** folder containing `data`, or the complete `undub` folder from PC SETUP. Allow about **2.5 GB** of extra internal storage.
3. When the import finishes, tap **Play**. Switch voices under **Settings → Japanese voices** before your next session. No recompilation is needed.

You supply the patch separately. [Patch setup and supported folders](android/undub/README.md)

Thanks to the creators of *The Last Story UNDUB v1.2* for the original Wii patch. **Vibe Slop Studios** and contributors added the [SETUP installer](https://github.com/thebradshaw/laststory-native/blob/6d0d6e52b1106e3023b72117ee125711361c5a50/setup/work.cpp#L301-L359) and [file overlay](https://github.com/thebradshaw/laststory-native/blob/6d0d6e52b1106e3023b72117ee125711361c5a50/docs/60fps.md#build-55-the-undub-patch-and-the-battle-start-label) to the PC port. **JS-linger** adapted that work for Android so you can install the patch directly on your device.

## HD textures

Once **Play** is available, open **Settings → HD textures → Choose folder**. Select an extracted Dolphin pack for *The Last Story* containing `tex1_*.dds` files. Allow enough free space for a private copy. ZIP archives and PNG textures are unsupported.

Start **Play** to use the pack. The game keeps its original art wherever the pack has no match. After playing, look for **HD textures · In use** under **Settings → Advanced → Last performance**. To compare, return to **HD textures** and select **Use original textures**. Switching takes effect on your next launch without recompiling. [Supported files and troubleshooting](android/README.md#hd-texture-packs)

Thanks to **Vibe Slop Studios** and contributors for the [PC texture loader](https://github.com/thebradshaw/laststory-native/blob/6d0d6e52b1106e3023b72117ee125711361c5a50/docs/60fps.md), **Matrix2525** for the HD GUI+ pack and **lunarEcho21** for the UHD pack. You supply the textures separately. Full packs still need testing on Android.

## Device testing

The **1080p+ / 60** preset targets 60 FPS. These results cover the opening section of the game.

| Device | Tested preset | Result |
| --- | --- | --- |
| Samsung Galaxy S25 Ultra | 1080p+ / 60 · 3× · Smooth 60 | First hour played |
| AYN Odin 3 | 1080p+ / 60 · 3× · Smooth 60 | First hour played. Both controller swaps tested in gameplay. Built-in speaker distortion resolved. [Bridge camera pans tested on 0.5.2](android/device/PACING052.md#on-device-results). |

At 3× the renderer draws a 1920 × 1344 image, then fits it to a 16:9 viewport. That gives 1920 × 1080 on a 1080p display. Output size follows Android’s display settings.

A replacement font loaded successfully through the HD texture importer. Japanese voices had about five minutes of playtesting during development. Full-game completion and a sustained 60 FPS lock remain unverified. Fast-forwarding cutscenes, returning to gameplay and encountering new shaders can still cause brief dips. The app caches shaders and prepares known ones before play.

### Primitive restart

Some Android drivers used to need a separate graphics call for every short strip of triangles. The renderer now groups compatible strips into one call. Drivers that support multi-draw continue to use it.

In a four-minute **Galaxy S25 Ultra** run at 3× with Smooth 60, the renderer issued **60,385** multi-piece draw calls. The same geometry would have required an estimated **1,310,385** under 0.46. That’s **95.4% fewer calls for those groups**. The busiest game update went from an estimated 23,262 to 696. These counts measure work submitted to the graphics driver. FPS gains depend on the device and scene.

If you see missing faces, flicker or stretched triangles, turn off **Settings → Advanced → Performance → Primitive restart**, save and restart play. Leave **Batch graphics calls** enabled. [Compare the same scene and export timings](android/device/RESTART.md).

## Controls and saves

| Action | How to do it |
| --- | --- |
| Use a handheld or gamepad | Leave touch controls on **Auto** to hide the overlay when a controller connects. |
| Swap controller buttons | In **Settings → Controls** or **Pause → Controls**, enable **Swap A/B** for A on the right or **Swap X/Y** for X on the left. The switches affect gameplay only. Menus and touch controls keep their layout. |
| Play by touch | Adjust size, opacity and haptics under **Settings → Controls** (**Touch controls** in 0.45). Tap the eye to hide the overlay and tap the screen to bring it back. |
| Pause | Press Android Back, swipe in from the edge, tap the pause icon or click both sticks together. |
| Navigate menus | Use the D-pad and A to select, B to go back, or tap the fixed **Back** button in Settings and Advanced. |
| Exit safely | Save in the game, pause, then choose **Return to launcher** and confirm. Pausing does not create a save state. |
| Move to another device | Use **Manage saves → Back up saves**. Import the game on the other device, then **Restore from backup**. [Save transfer guide](android/SAVES.md) |

**Back up your saves before uninstalling or clearing app data.** Both actions remove the installed game and its local saves.

### Audio

Start with **Balanced**, the 48 kHz default. If the speakers crackle or screen recording distorts the sound, try **Settings → Audio → Compatibility**, save and relaunch the game. This switches to OpenSL ES with a larger buffer. **Original** restores the earlier low-latency settings. Changing audio modes requires no recompilation.

## Reporting a problem

Open **Settings → Advanced → Last performance** before starting another session. Include your device, app and Android versions, settings and steps to reproduce the issue. For stutters, include display gaps and shader timings. For distorted sound, include the driver, underruns and dropped blocks.

**Settings → Advanced → Benchmark** runs a short route with cutscenes, fast-forwarding and a return to gameplay. Optional visual traces can contain game images, player names and dialogue. Keep them private. Please leave game files, compiled libraries, keys and saves out of bug reports.

For a vibrating shadow, select **Settings → Advanced → Shadow replay → Play and record**. Move with the shadow in view, then select **Return to launcher → End session**. Return to **Shadow replay → Save ZIP**. The recorder keeps up to 48 updates locally and runs only for that session. The export contains numerical drawing and motion data. It excludes images, audio, game files and saves.

## Developer guide

This source snapshot uses [laststory-native at `6d0d6e5`](https://github.com/thebradshaw/laststory-native/tree/6d0d6e52b1106e3023b72117ee125711361c5a50) and [WiiKit at `241ab87`](https://github.com/vs-sr-dev/wiikit/tree/241ab87091571df299196d1064eb2791d111eeed). The build applies the [PC runtime patch](patches/wiikit-local.patch) before the Android patches.

Build from the [v0.5.2 source](https://github.com/JS-linger/last_story_android_port/tree/v0.5.2). The tag includes all changes since v0.49.3. The player supplies the game after installation.

- [Sign the 0.5.2 update on Windows](SIGNING.md). Put [the portable signer](Sign-LastStory-0.5.2.cmd) beside the matching unsigned APK and double-click it. Updates to public installs require the original release key.
- [Build and sign the ARM64 installer](SIGNING.md). On Linux x86-64 or Ubuntu under WSL2, prepare the SDK and run `python3 android/device/build_device.py`. Sign the resulting aligned APK with your own key. Release signing is separate from compilation.
- [On-device compiler](android/device/README.md#rebuilding-the-release). All project-specific code, including the Java compiler driver, native launcher and 32 link objects, builds from source. The installer bundles [pinned LLVM and Python tools](android/device/toolchain/README.md) so the phone can compile offline.
- [Run the host and renderer tests](android/device/README.md#verification). Start with `bash android/tests/source.sh`. The optional ARM64 test runs the packaged translator, compiler and linker on a synthetic example.
- [Other developer variants](android/README.md#optional-developer-builds-on-a-pc). The desktop-compiled and [hybrid](android/PUBLIC.md) workflows produce different packages. Keep personal static builds private.

The Android file picker, diagnostics and private storage design drew inspiration from [freefrank/LostOdysseyRecomp](https://github.com/freefrank/LostOdysseyRecomp).

### Interpolation fixes and tests

The Android port adapts the PC renderer to OpenGL ES. A dedicated thread uses timing feedback from the display to space frames evenly. Three changes improve motion between game updates.

- **Fast movement.** The renderer checks for steady travel so it can distinguish a long stride from a teleport.
- **Characters and equipment.** Related joints use the same pose across material passes. The renderer checks that the sword, grip and other attachments rotate around a consistent pivot.
- **Scenery and lights.** The renderer separates stationary objects from moving parts and rejects unreliable matches when the camera cuts.

Some interpolation errors also affected the PC revision used for this port. Others arose during Android development.

The [fast vertical motion test](android/device/MOTION-032.md) uses synthetic geometry. It checks the positions of two parts in each of 24 intermediate frames. A position passes if it lands within 0.6 pixels of its target at the internal rendering resolution.

| Renderer | Positions within tolerance |
| --- | ---: |
| [PC revision `6d0d6e5`](https://github.com/thebradshaw/laststory-native/tree/6d0d6e52b1106e3023b72117ee125711361c5a50) | 0 of 48 |
| Android before the fast-motion fix | 0 of 48 |
| Android with the fast-motion fix | 48 of 48 |

See [joint matching](android/device/SHARED.md), [weapon motion replay](android/device/WEAPON.md) and [scenery tests](android/device/SCENERY.md) for details.

### Comparing motion modes

- **Smooth 60** targets 30 game updates and 60 displayed frames per second.
- **Original 30** disables intermediate frames.
- **[Test Native 60](android/README.md#test-native-60)** targets 60 game updates per second without interpolation. This experiment uses a temporary copy of your saves. **Use regular Play to keep progress.**

**Improved motion interpolation** is on by default. To compare with baseline position matching, keep **Smooth 60** selected. Turn off **Settings → Advanced → Performance → Improved motion interpolation**, save and start **Play** again. This disables the newer weapon and joint corrections while keeping intermediate frames.

## Licence and acknowledgements

See [distribution notes and corresponding source](DISTRIBUTION.md) before redistributing a build. The Android additions follow the project’s [GNU GPL v3 licence](LICENSE). The original [pc-thelaststory](licenses/pc-thelaststory-MIT.txt) and [WiiKit](licenses/wiikit-MIT.txt) notices are preserved. See the [third-party notices](licenses/) and [dependency notes](android/README.md#licence) for SDL, the RVZ codecs and other components.

This independent fan project is unaffiliated with Mistwalker, AQ Interactive, Nintendo or XSEED. The game, artwork and trademarks belong to their respective owners.

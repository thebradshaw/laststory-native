# The Last Story Native 0.5.2 · Android

[Version 0.5.2](PACING052.md) refines camera motion in Smooth 60 and adds a game language setting. It compiles the US Wii game on your device and includes the [Smooth 60 shadow fix](#character-shadows) confirmed on the AYN Odin 3.

## Installation

### Update in place

1. Save in the game and return to the launcher. Keep the installed app and its data. You can [back up your saves](../SAVES.md) before updating.
2. Install `The-Last-Story-Native-0.5.2-arm64-v8a.apk` over the existing app. The update requires the same app ID (`org.laststory.nativeport.wiikit.portable`) and signing certificate. This includes the public builds from 0.44 onwards and compatible test updates. If you already have the signed 0.5.2 build with version code **58**, you can keep it.
3. Open the launcher and wait for **Play**. Your saves and settings carry over. Leave at least 512 MiB free for the compiler check. The launcher can relink [cached ARM64 code](#arm64-cache) or rebuild from the existing import if the cache is missing or invalid. Skip **Recompile on device** for a routine update.

A separate test app with a different package ID has its own storage. Use the [save transfer guide](../SAVES.md) to move progress to the public edition.

### First installation

1. Install the signed ARM64 APK on Android 9 or newer with OpenGL ES 3.2. Allow about 6 GB of internal storage in addition to your RVZ.
2. Tap **Choose RVZ** and select your own unmodified US Wii game (disc ID `SLSEXJ`). Keep the launcher open during extraction and compilation.
3. Once **Play** is available, choose **Settings → Graphics → 1080p+ / 60 → Save** for the 3× Smooth 60 preset, then tap **Play**.

### Game language

Open **Settings → Game language**, select **English**, **Français** or **Español** and choose **Save**. The next launch uses that setting for game text. You can switch back to English the same way without importing again.

### Optional voices and textures

- **Japanese voices**. English voices are the default. After game import, select **Settings → Japanese voices → Choose folder** and import your [UNDUB v1.2 patch or prepared PC folder](../undub/README.md). Allow an extra 2.5 GB for the installed patch. Switching voices keeps your saves and requires no recompilation.
- **HD textures**. Open **Settings → HD textures → Choose folder** and select your [extracted Dolphin DDS pack](../README.md#hd-texture-packs). Allow space for a private copy. Start **Play**, then return to **Settings → Advanced → Last performance** to check for **HD textures · In use**.

## Character shadows

Previously, the camera and equipment could move halfway between game updates while the body shadow jumped ahead to the next pose. Replaying the Odin 3 bridge recording with the fix interpolated all 144 previously missed body draws and left all 192 equipment draws unchanged. A separate check on the handheld confirmed that the visible vibration was gone on that route.

Use **Smooth 60** and leave **Improved motion interpolation**, **Interpolate character shadows** and **Interpolation refinements** on under **Settings → Advanced → Performance**. The separate **HQ shadows** graphics option controls shadow quality. The fix also works with it off.

For a vibrating shadow, select **Settings → Advanced → Shadow replay → Play and record**. Move with the shadow in view, then select **Return to launcher → End session**. Return to **Shadow replay → Save ZIP**. The recorder keeps up to 48 updates locally and runs only for that session. The export contains numerical drawing and motion data. It excludes images, audio, game files and saves.

## Audio

Open **Settings → Audio**, select a mode and choose **Save**. The next game launch and subsequent benchmarks use that mode. You can change modes without rebuilding.

- **Balanced** requests standard-latency AAudio at 48 kHz with 768 frames per callback. Try this first.
- **Compatibility** requests OpenSL ES at 48 kHz with a larger 1,024-frame buffer. Try this for distortion at startup or during screen recording. You may hear sound a little later.
- **Original** restores the previous low-latency AAudio request with 256 frames. SDL normally opens a 44.1 kHz device for that request.

If the selected driver fails to open, the app tries the other driver once. The original mix stays at the Wii audio interface rate. **Settings → Advanced → Last performance** shows the opened driver, negotiated output format, last sampled source queue, cumulative source underruns and dropped blocks. Source counters cannot detect a missed deadline inside the device mixer. **Copy last log** also retains those lines for long sessions. The standalone diagnostics probe uses the bundled baseline runtime. Check the output after regular Play.

To run the desktop audio test after the host build, use `bash android/tests/audio_output.sh`. It checks stereo, pitch, rate changes, pause and starvation recovery using SDL's dummy device. It does not exercise Android speaker drivers.

## Launcher navigation

In **Settings** and **Advanced**, **Back** stays in the top left as you scroll. Tap it to return one level. On a controller, press B or press Up from the first item and select **Back** with A. Leaving Advanced returns focus to the Advanced button in Settings.

## Pause and controls

The two button swaps are independent. Find them in **Settings → Controls** and **Pause → Controls**. The default is A on the bottom and X on top. Enable **Swap A/B** to move A to the right, **Swap X/Y** to move X to the left, or both. Only the physical gamepad during gameplay changes. The launcher, pause menu and touchscreen keep their original controls. Both switches are off by default.

During regular Play, swipe in from an Android Back edge, press Back or Escape, tap the pause icon next to the eye, or click both sticks together (L3 + R3). Guide also works when the system passes it through. Start and Select remain + and −. B keeps its in-game action.

- Use the D-pad or left stick to navigate, A to select and B to go back. Back or B from the main pause screen resumes. In a submenu either returns one level.
- **Controls** changes the controller layout, touch mode, size, opacity and haptics. Done or Back applies the changes for play. Returning to the launcher through the menu stores these settings for the next ordinary launch. Diagnostic and benchmark sessions use separate controls.
- **Return to launcher** opens a confirmation with **Stay paused** selected. **End session** discards unsaved progress. Save in the game before leaving.
- Switching apps or sleeping requests pause. Resume manually after returning. Android can reclaim a background process. Pause does not provide a persistent save state.

For an Odin 3, keep **Auto** to hide touch controls when the built-in pad is detected. For a phone, tap the eye to hide the controls and tap the screen to reveal them. To move progress to another device, follow [the save transfer guide](../SAVES.md). Only the saves transfer. Each new installation imports its own copy of the US game.

## ARM64 cache

The first full build retains 231 ARM64 object files in private storage (about 83 MiB in host tests). Renderer changes can reuse them. The launcher checks both game inputs and authenticates all objects before linking them with the new runtime from the installed APK. Look for **Updated using cached ARM64 code**. Ordinary launches continue to check the existing library. Keep app data intact.

A changed translator, compiler, flags, target, headers, missing key or invalid object set can require another full compile. **Settings → Game files → Recompile on device** also forces one. Retry an interrupted update normally first. If a cached link repeatedly fails, use that manual rebuild as a repair. If cache storage fails, the game can still use its sealed library and the launcher reports the cache failure.

[WiiKitCompiler](java/WiiKitCompiler.java) calls the progress listener after checking the US game inputs and before running any translator. The caching wrapper can stop there to reuse verified objects. On a full compile the terminal callback runs after LLD exits. The wrapper moves the objects to an inactive directory in the same filesystem, then commits the new slot and its authentication tag together after the compiler seals the library. The tag covers the game inputs, object names and contents, and code generation fingerprint. Change the object schema ID in the builder if a new generator changes the ARM64 calling convention or layout. Increase the Android version code on each release.

## Playing and diagnosing

Use **Play** with 3× Smooth 60. It targets 30 game updates per second with an interpolated picture between updates. Existing graphics settings carry over. No manual shader warm-up is required. Choose **Settings → Graphics** to change the picture or turn on the FPS display for the next launch. The following tools are under **Settings → Advanced**.

- **Primitive restart** is on by default. After playing, open **Last performance** to inspect [draw call grouping](RESTART.md).
- **Performance → Improved motion interpolation** is on by default. It checks the common pivot of moving equipment during ordinary Play, including the first stride after a pause. Turn it off, save and start Play again to use baseline position matching without recompiling. This also disables the weapon and joint corrections. Compare regular Play sessions at the same graphics settings. Benchmark uses its own presets.
- **Record frame timings and motion samples** saves timing data during dedicated presentation. With Improved motion on, ordinary Play also stores up to 256 numerical samples of interpolated draws locally. To share a run, exit to **Last performance → Export trace → Save ZIP** before the next Play. Choose **Without images** if offered. This works without marking a glitch or recording images. Nothing is sent automatically. Turning timing collection off leaves the correction enabled.
- **Prepare shaders before play** loads existing programs. A sparse installation starts by compiling directly, then unlocks background compilation when 96 program sources are available. First-use stutters are still possible.
- **Compile new shaders in the background** is on by default. A single worker prioritises recurring materials and warms the specialised shader in a shared EGL context. The renderer switches after a complete frame when the GPU signals readiness. If sharing fails, the previous shader policy remains available. Disable this option while keeping preparation enabled to compare the previous behaviour.
- **Last performance** shows background compilation status and totals when reported by the renderer. With improved motion active, the **Matrix pairs** line counts matched transforms, those with a verified model, rejected steps recovered by the new checks and steps still treated as jumps. The **Scenery** line tracks matches by fixed centre, newly visible sections and rejected jumps among ordinary draws. These counts describe matrix decisions and can include moving props. The **Placement** line counts rigid loads using independent checks and draws protected by the stationary mesh check. The **Poses** line counts model and camera pairs, whole-pose jumps, blended matrix loads, linear fallbacks and root-only movement. These totals accumulate during play. Each picture can contain thousands of transforms. Timing data rolls over after 16,384 pictures, about 4½ minutes at 60 FPS. Export a trace before the next session.
- **Performance → Record… → Weapon motion → Play and record** collects a [short replayable walk](WEAPON.md) with 120 pose updates and 200 game thumbnails. This one-shot mode takes about 108 MiB of working storage plus the ZIP.
- **Performance → Record… → Visual glitch → Play and record** records up to 200 game images at 320×180 in about 44 MiB. Normal play leaves this off. Tap **Mark** as soon as a visual error appears. The first mark keeps recent images and about half a second afterward. Timing collection stops before it would overwrite that clip. Play can continue. Exit and choose **Last performance → Export trace** with thumbnails. Images may show names and dialogue. Recording can affect performance.
- **Benchmark** runs its own preparation route. Each measured pass receives a fresh copy. After a completed suite, the launcher copies new, verified preparation sources to the normal cache. Timed runs never seed one another. The scripted gameplay segment lasts about ten seconds. Sustained gameplay needs separate evaluation.

<a id="rebuilding-the-preview"></a>

## Rebuilding the release

Use Linux x86-64 or WSL2, Python 3.12+, Git, JDK 21, CMake, Ninja, GNU Make, dpkg, Android SDK Platform 36, Build Tools 36.0.0 and NDK r28c. Follow the [build and signing guide](../../SIGNING.md) for the complete setup. From the repository root, run

```bash
python3 android/device/build_device.py
```

The builder writes an aligned, unsigned `build/android/device/The-Last-Story-Native-0.5.2-arm64-v8a-unsigned.apk`. No APK, translated gameplay code or disc image enters the build. The launcher compiles Java sources from `android/java/` and `android/device/java/`. The declarations in `android/device/stubs/` are only for other developer variants.

The native build stages WiiKit, applies the runtime patches, builds SDL, the RVZ importer and a synthetic four-instruction diagnostic, and compiles all 32 C++ objects used for on-device linking. It builds the [Python launcher](bridge/generator.c) and GNU libiconv from source. The [dependency stage](toolchain/README.md) verifies third-party packages and prepares the CPython 3.14.5 standard library, LLVM and related libraries. Clang 21.1.8 still uses `-O1` for translated gameplay. Only the Android device creates the player's library during normal use.

## Verification

The source suite includes an integration test of the Java build, cache and sealing paths with stand-in tools and a temporary host key. For an optional check with the actual packaged ARM64 tools, follow [check_arm64.py](bridge/check_arm64.py) on Linux. That check uses Android 9 system libraries and QEMU to run a synthetic WiiKit translation, compile and link it, and exercise 1,024 guest calculations. Only use a trusted local build.

```sh
bash android/tests/source.sh
python3 android/build.py --portable --host-test
for check in render_options pose_stream presenter interpolation gameplay_trace trace_scenes shader_warmup gles_stream motion_log motion_replay; do
    bash "android/tests/$check.sh" || exit 1
done
TLS_TEST_CACHE_SUITE_ONLY=1 bash android/tests/interpolation.sh
bash android/tests/freeze.sh
bash android/tests/play_pause.sh
TLS_TEST_PLAY_PAUSE=1 bash android/tests/interpolation.sh
```

The pause checks exercise the guest interrupt boundary, timers, retrace, DMA, queued dummy audio, a virtual SDL gamepad and shutdown with the guest parked. The last command checks the shared EGL presenter with a pause, a surface restart and exact synthetic frame positions. Android Back gesture delivery, system sleep, the hardware pad and physical audio still need a device test.

Host tests use Mesa EGL. They cover a 96-material burst, delayed GPU fences, restart, standby and resume, benchmark isolation, moving attachments, camera cuts, teleport rejection and timing retention. To isolate the 3× attachment tests, set `TLS_TEST_ATTACHMENT_ONLY=1` when running `bash android/tests/interpolation.sh`.

### Motion checks

Run the [weapon replay](WEAPON.md), [attachment checks](SHARED.md), [motion guard tests](GUARD.md), [replay checks](REPLAY.md), [placement checks](PLACEMENT.md), [scenery checks](SCENERY.md) and [pose tests](MOTION.md) alongside the earlier grip and blade controls. The first pass reproduces older motion errors deliberately.

```sh
TLS_TEST_MOTION_COMPARE=1 TLS_TEST_ATTACHMENT_ONLY=1 bash android/tests/interpolation.sh
```

### Walking and turning checks

Five synthetic scenes each draw the grip and blade separately on the GLES target. The test reads back both parts after each real and interpolated frame. It checks their horizontal centres against the authored motion and measures area to detect shrinking on mirrored turns. Failure means either centre is off by over one internal pixel or either area changes by over 3%.

The table compares failures in the same test cases before and after the fix.

| Test | Before | After |
| --- | ---: | ---: |
| Small movements far from the world origin | 17/57 | 0/57 |
| Another mesh uses the same tag | 8/57 | 0/57 |
| Extra material pass on alternating frames | 17/57 | 0/57 |
| Moving grip starts a turn | 16/57 | 0/57 |
| Mirrored turn | 17/57 | 0/57 |

The largest centre error across these fixtures fell from 58.294 to 0.049 internal pixels on Mesa. A separate transform test checks that the lighting normal and the direction used for reflections follow the halfway rotation. This fix applies only to the tagged companion load with a matching normal and a verified inverse transpose. Real gameplay, sustained temperature and Android driver behaviour remain device checks.

## Release checks

The 0.47 renderer was tested on a Galaxy S25 Ultra at 3× with Smooth 60. Further hardware coverage, especially on Snapdragon 8 Gen 2, is welcome.

- [Compare primitive restart on and off](RESTART.md). Keep the same settings and camera route. Record any flicker, missing triangles and display gaps.
- After installing the game, open **Settings** on a compact landscape screen or with large text. Start a swipe on **Controls**, scroll down to **Advanced** and tap it. Check that **Back** stays visible and that the D-pad reaches the last item on each page.
- With touch controls off, try both button swaps separately and together while paused. Resume and check all four physical buttons, return to the launcher and confirm the setting survives another launch. Enable touch controls and check that the on-screen X and Y still match their labels.
- Import a DDS pack, play a scene it covers and check **Last performance** for **HD textures · In use**. Switch to **Use original textures** and compare the same scene.
- Update an earlier release-signed installation with a valid cache. Check for **Updated using cached ARM64 code**, load a save in English, then [test Japanese playback and switching](../undub/README.md#check-playback).
- Test the exact release-signed APK on hardware. Verify fresh import, cancellation, recovery, save restoration, touch and handheld controls, audio, restart and longer gameplay outside the benchmark route.
- Back up the external signing key. Verify the published certificate and keep the signed file checksum separate from the unsigned one.
- Tag the exact build commit and check GitHub’s automatic **Source code (zip)** for the [matching sources and notices](../../DISTRIBUTION.md). The workflow tests both the unsigned device edition and the separate hybrid variant. It does not receive release credentials.

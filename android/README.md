# The Last Story Native · Android 0.5.2

The [on-device edition](device/README.md) compiles the supported US Wii game on your phone or handheld. [Version 0.5.2](device/PACING052.md) improves frame pacing during long camera pans and lets you choose the game language independently of the voice patch.

For a source build, see [building and signing](../SIGNING.md). The hybrid and private static variants have separate build instructions below.

## Install on a Galaxy S25 Ultra or Odin 3

**Updating an existing installation**

Save in the game, return to the launcher and [install the signed 0.5.2 APK over your existing app](device/README.md#installation). If you already have the same signed 0.5.2 build (version code **58**), you’re up to date. Keep the app and its data in place. Wait for **Play** while the launcher checks your import and relinks any valid ARM64 cache.

**First installation**

1. Install `The-Last-Story-Native-0.5.2-arm64-v8a.apk` on an ARM64 device with Android 9 or later and OpenGL ES 3.2.
2. Open **Settings → Controls**. Try the buttons and drag both sticks, adjust size, opacity and haptics, then choose **Done**. The settings carry over to the next launch. **Settings → Advanced → Run diagnostics** separately tests the interpreter, graphics, audio and physical gamepad.
3. Leave roughly 6 GB free in internal storage in addition to your original RVZ. Tap **Choose RVZ** and select your own unmodified US Wii release (`SLSEXJ`) in Android’s file picker. A local file on the device or a microSD card works if the provider allows random access. Copy cloud files to local storage first. No PC conversion or compilation is required.
4. Keep the launcher open during the one-time extraction and compilation. It checks the disc ID and executable revision, extracts into a private staging directory, verifies the file list and enables **Play**. Subsequent launches use the installed copy. You can cancel an import without deleting a previous install. Replacing an existing import needs room for the new copy in addition to the current one.
5. If launch fails, reopen the app and use **Settings → Advanced → Copy last log**. Share the relevant diagnostic text only. Save a copy of the log before trying another launch.

**Choose folder** remains available for an existing extraction containing `sys/`, `files/`, `ticket.bin` and `tmd.bin`. If the folder lacks metadata, import the RVZ instead. Raw ISO, WBFS, WIA and ZIP files are unsupported.

The portable app requests read access to the selected file or folder through the system picker. It runs offline and leaves the original unchanged. The app stores the extracted game, `nand/` saves, controls and logs in private storage for the selected app ID. The SDL activity runs in a separate process so the importer can reopen after a failed launch. Uninstalling the portable app deletes its copy and saves. Use **Manage saves** to [back up and restore regular saves](SAVES.md) before uninstalling. Keep your original RVZ.

## Game language

The [game language setting](../README.md#game-language) applies to in-game text and subtitles on the next launch. It is independent of Android’s system language. Benchmarks keep their own English settings.

## Japanese voices

English voices are the default. Once **Play** is available, open **Settings → Japanese voices → Choose folder** and select your own unpacked UNDUB v1.2 patch or prepared PC folder. The [Japanese voice guide](undub/README.md) explains folder layouts, storage and switching voices.

## HD texture packs

Extract your Dolphin pack first. Once **Play** is available, select **Settings → HD textures → Choose folder**. Choose one pack folder. Subfolders are included. Keep the launcher open while it checks and copies the files. Large packs can require several gigabytes of free internal storage in addition to the original folder.

- Use Dolphin `tex1_*.dds` names. Supported files include DXT1, DXT3, DXT5, BC7 and 32-bit RGBA or BGRA. Each file can be up to 4096 × 4096 and 96 MiB. The importer skips unsupported files and duplicates. A PNG-only folder will fail to import.
- Regular **Play** uses the installed pack, including during [shadow replay capture](device/README.md#character-shadows). Diagnostics, benchmarks, the two **Record** modes and **Test Native 60** use the original textures. After playing, return to **Settings → Advanced → Last performance**. **HD textures · In use** means the renderer selected a replacement. **No replacements drawn** can mean the pack has no match for the scenes you played.
- **Use original textures** switches the pack off without deleting it. **Replace pack** keeps the current copy until the next import succeeds, so allow space for both. **Remove pack** deletes only the private copy. None of these actions changes saves or recompiles the game.

The PC loader matches textures and palettes. Android decodes requested DDS images on a background thread using [bcdec](https://github.com/iOrange/bcdec/tree/80859ed3b7afb1c527a2a99d70c61457bea72d0c) by Sergii Kudlai. It preserves embedded and separate mipmaps and generates missing levels. The renderer uploads up to 4 MiB per command buffer and budgets 256 MiB for resident HD pixel data. This excludes driver overhead, the decode queue and the rest of the game. Original art stays visible until a complete replacement is ready.

For synthetic checks, run `bash android/tests/source.sh`. After staging WiiKit, run `sh android/tests/hd_textures.sh` for the loader and `sh android/tests/hd_upload.sh` on a host with Mesa EGL and GLES development files for pixel readback, eviction and upload failure tests.

## Audio output

Start with **Balanced**. If you hear distortion, return to the launcher, select **Settings → Audio → Compatibility**, save and start Play again. **Original** requests low-latency AAudio with 256 frames. See [audio modes and troubleshooting](device/README.md#audio).

## Pause and navigation

Use Android Back, the edge swipe, the pause icon, Escape or both stick clicks together. While paused, choose **Resume**, **Controls** or **Return to launcher**. Use the D-pad, A and B. Confirming **End session** leaves the game without saving. A cancelled gesture has no effect. Benchmark and diagnostic sessions retain their own Stop and Close actions.

The [pause guide](device/README.md#pause-and-controls) explains sleep, controller input and touch preferences. To move progress to another device use [Manage saves](SAVES.md).

<details>
<summary>Internal development history</summary>

The first public Android build was 0.44. These notes describe internal tests that informed its design.

### Static compilation

The static variant compiles the game on a PC. The [personal build command](#private-arm64-compilation-with-the-portable-launcher) reads the two compilation inputs directly from a local RVZ. The phone imports the game data separately.

New installations can compile material shaders on first use. The benchmark runs a separate preparation pass to reduce the influence of an empty shader cache. **Manage saves** adds backup, restore and one local undo for regular Play. The new package name isolates this install from older builds.

### Launcher and renderer changes

The Android launcher uses original adaptive artwork, including a themed icon layer for Android 13 and newer. First launch presents the US RVZ and folder choices. After import the primary action becomes **Play**. Open **Settings → Advanced** for diagnostics and logs or **Settings → Game files** to replace an import. **Back** stays visible as you scroll in both Settings and Advanced. The developer export is available only on hybrid installs with a verified import.

New installs start with the FPS overlay hidden. The hybrid preview also starts with timing capture off and conservative 1× / 30 FPS graphics. Private static builds default to 3× Smooth 60. Existing preferences carry over when updating with the same ID and signing key. To collect timings, enable **Performance → Record frame timings** before launching.

The renderer keeps transform buffers and camera scratch space between frames. It skips zeroing 1,436 bytes per reused draw before overwriting the same data. Replay uses only live draws. A new 3× pixel test covers two consecutive camera cuts and the first subsequent midpoint. Deliberate cut suppression, visual settings and display scheduling remain unchanged.

The [hybrid build workflow](PUBLIC.md) builds a separate hybrid package with no game inputs. Use `bash android/tests/public.sh` for a local build and preflight. The release signing option is isolated from static translation. The workflow makes no uploads.

### Scene changes and texture uploads

**Performance → Optimise scene changes** is on by default. The renderer reuses the saved colour and depth image for the single intermediate picture in Smooth 60. Multiple replays keep separate snapshots. The renderer can also discard the previous contents of a fully overwritten intermediate colour target. Timing, resolution, bloom, interpolation rules and game speed are unchanged. Switching this option off restores the previous upload and copy paths.

With **Direct graphics uploads** enabled, the app probes the driver by uploading and reading back a small texture. Supported drivers can use a 32 MiB coherent pixel unpack buffer for RGBA8 transfers from 128 KiB through 4 MiB. The renderer polls fences without waiting. It uses the ordinary path when all eight pages are busy, a transfer is ineligible or the driver fails the probe. The startup log includes `ES unpack` when probing. CPU copies, GPU work and driver synchronisation can still cost time.

In an S25 Ultra trace before this change, 50 of 14,286 known display intervals exceeded 25 ms. Seventeen of 22 camera cuts had a hold on the cut or the next picture. A hard cut can skip a midpoint to avoid blending two scenes. A separate 25,586 KiB texture burst took 35.45 ms in upload calls, with 108.2 and 91.5 ms screen intervals nearby. This burst also appeared before scoring in each of six earlier benchmark passes. The upload change targets that recurring workload. The local tests establish rendering correctness on synthetic scenes. Any improvement on the phone remains unmeasured.

### Display deadlines

**Protect short display deadlines** is on by default in **Performance**. When the phone is running at a matched 60 Hz and predicts less than 12 ms of positive compositor latency, the presenter requests one refresh later. It caps the request at 24 ms ahead of the scheduling decision. This can add up to one refresh of latency. It leaves the game update rate, swap deadlines, queue depth and interpolation settings alone. The option requires adaptive pacing, **Space out late frames**, **Reduce GPU stalls** and **Steady scene transitions**. Turn only this option off to compare baseline display timing.

The last display copy of an interpolated frame can now discard the temporary depth buffer. The next replay restores it before use. This allows mobile GPUs to avoid a redundant memory write. The gain depends on the driver.

An earlier Galaxy S25 Ultra benchmark had 171 missing gameplay display timestamps. All coincided with an 8.33 ms compositor prediction. The last two passes also contained 128 confirmed gaps over 25 ms during transition and gameplay, even though each gameplay section submitted 600 frames. The timing change targets this pattern. Replaying the recorded swaps tests which deadlines the app requests. Only a phone can tell us how Android actually presents them.

</details>

## Unattended gameplay benchmark

From the WiiKit or Static launcher, select **Settings → Advanced → Benchmark → Run all 6**. Keep the app in the foreground. The app keeps the screen awake and controls the game. **Fast only · 3** runs just the accelerated half. Tap **Stop suite**, press Back or use the handheld’s B button to stop. Leaving the game can interrupt a pass. The launcher retains completed results. Export before starting another suite.

The suite starts with an unscored Standard run at the first pass’s cutscene speed. It copies the normal shader cache and compiles new materials on first use. Preparation must finish the route, release the timing file and leave at least 64 nonempty shader sources. This threshold is a heuristic. The launcher stops an incomplete preparation before timing starts.

Each measured pass starts a fresh game process with an empty temporary save directory and a private copy of that prepared cache. Timed passes never inherit each other’s new sources. The report includes fallback draws, total draws and new sources per phase. A gameplay phase entirely on fallback shaders is ineligible. The ZIP excludes the preparation pass and cache. After the last pass, new valid shader sources from preparation are retained for normal play. Settings, saves and **Last performance** stay separate. All passes request static code, direct uploads, batching, shader preparation, dedicated adaptive presentation, 3× rendering (1920×1344 before widescreen correction) and Smooth 60. Smooth 60 has about 30 game updates plus 30 intermediate pictures per second. The FPS overlay and thumbnail capture are off.

| Profile | Difference from Standard |
| --- | --- |
| Standard | Current pacing and renderer, 100% bloom, normal ray resolution and colour grading |
| Baseline (labelled `0.21 renderer` in the app) | Internal comparison profile that keeps current timing and disables **Optimise scene changes** |
| Light effects | Keeps current pacing, turns off bloom and halves ray resolution |

The full order is Standard normal, Baseline fast, Light effects normal, Light effects fast, Baseline normal and Standard fast. Each pair has the same average position. This reduces bias from a steady temperature change. Driver caching, clocks and changing thermals can still influence the results. Each condition runs once. The shorter suite runs Standard, 0.21 renderer and Light effects in that order.

### What the runner checks

The script uses Classic Controller input and the US executable’s live state. It confirms through the fresh title menu and looks for the first event segment that accepts fast-forward. The normal pass lets that scene play. The accelerated pass presses A when the game permits fast-forward and checks the event manager’s speed and fast-forward flag on four updates. A skip-only segment never receives that command. The script allows up to three minutes to find an eligible scene and four more minutes to finish the measured route. A separate activity timer caps each pass at 7½ minutes.

The transition starts when the foreground event clears. The runner waits for 75 consecutive game updates in field mode with recent player updates and no observed fade mask. It then scripts walking and a camera sweep for up to ten seconds. A new scene can end that sample early. A short interruption, missing game state or unconfirmed speed leaves a diagnostic trace. An Android interruption or game process failure stops the suite.

Scores use Android display timestamps. Intervals are assigned to the phase of the picture that ends the interval using its queue timestamp. A very long hold at the return to gameplay therefore remains measurable. The report separates real and interpolated FPS, 99th percentile and worst intervals, gaps over 25 and 42 ms, and motion jumps at otherwise regular display cadence. Jumps flag missing picture steps. They cannot identify a misdrawn sword or another visual defect.

For each interval over 25 ms, the score adds its excess above the typical frame period and scales to one minute. Lower scores indicate less time spent holding a frame. Each phase contributes equally, as does each selected speed. A short phase can be sensitive to a single hitch. A score requires the selected resolution, sufficient display coverage, ordered route markers and a complete capture. A comparison also requires every scheduled pass, the same initial scene ID and actor movement in each run. The launcher never applies a result automatically.

When fewer than 90% of a phase’s intervals or too little of its duration are observed, the report keeps known gap counts and withholds that phase’s FPS. It separates missing timestamps on real and intermediate pictures, explicit invalid presentation events from EGL, and exposure to short compositor predictions. Compare similar exposure across profiles. A missing timestamp can obscure two adjacent intervals. It does not establish a dropped picture by itself.

The benchmark also reports the largest texture burst of at least 4 MiB before the scored scene. It shows the host upload time, whether any upload used the unpack buffer and the worst confirmed display interval across up to six swaps starting at the burst. Compare Standard with Baseline at the same speed. This diagnostic stays outside the phase score. Earlier exports retain their original profile names.

### One export for the whole suite

**Export ZIP** saves a private report with timings, scene and state markers, device model, Android API, thermal status, settings and pass order. It excludes game assets, save data, raw logs, audio and pictures. Partial results can be useful if a menu or scene differs from the expected route. The normal trace export remains available separately.

To inspect the suite locally with Python 3, choose a new output folder. These commands use the Standard fast-forward pass as an example.

```sh
python3 android/tools/benchmark_trace.py --input TLS-Benchmark-0.5.2.zip --out suite052
python3 android/tools/gameplay_trace.py --input suite052/pass1/frames.bin --out suite052/standard-fast
```

Each profile uses an even pass number for normal speed and the next odd number for fast-forward. Standard uses 0 and 1, Baseline 2 and 3, and Light effects 4 and 5. The splitter writes a machine-readable index and copies complete timing rings into `suite052/qa` for offline pacing tests. The pass directories also contain incomplete diagnostics when available. The events file uses nanoseconds since the start of the timing ring. The state markers capture changes in menu, actor, mask, event and speed flags for diagnosing an interrupted route. A replay can compare scheduling policies against captured arrivals. Actual phone display timing still comes from the physical run.

To compare presentation requests for a benchmark export with timing data, build the replay tool against EGL and use another empty destination.

```sh
c++ -std=c++20 -O2 -Iandroid/native android/tools/replay_trace.cpp -lEGL -o /tmp/tls-replay
python3 android/tools/benchmark_trace.py --input TLS-Benchmark-0.5.2.zip --out suite052-compare --compare-targets /tmp/tls-replay
```

The replay first verifies recorded decisions. It writes per-picture targets to each pass directory and phase counts to `targets.json`. Compare the number of requests less than 12 ms ahead of the captured swap. Workloads keep their observed arrival times and service costs, so these counts measure a scheduling change only.

Run the scripted input, controller state, temporary storage, per-phase scoring, export and import tests without a game image using

```sh
python3 -m unittest discover -s android/tests -p 'test_benchmark*.py'
```

### Repeatable Android and ARM64 checks

The separate Android smoke test uses the launcher bytecode and SDL in an x86_64 test package. A simulated scene, player and display exercise the activity handoff, reporting and file locks without opening a disc. The test APK has its own installation ID and signing key, and does not ship in the ARM64 game build. On Linux with an x86_64 Android emulator, use

```sh
python3 android/build.py --portable --abi x86_64
bash android/tests/benchmark_android.sh
adb install -r build/android/benchmark-test/fixture.apk
adb shell am start -W -n org.laststory.benchtest.portable/org.laststory.nativeport.BenchmarkActivity
```

Select **Run all 6**. The injected workload has one 33.3 ms display interval in each transition. All six passes should qualify and tie. The script uses the private arm64-v8a build’s launcher DEX when present. Rebuild it first when testing changes to the launcher.

After a private static build, use the NDK tools and QEMU user mode to check the segment lookup against the compiled game function. The same test checks the static dispatch table, hooks and ARM64 matrix functions.

```sh
bash android/tests/benchmark_arm64.sh /path/to/TLS-Static-Inputs.zip
```

## Graphics

A fresh Static install selects **3× · 60 FPS**. Updates preserve saved graphics settings. To select the same mode manually, open **Settings → Graphics** on the launcher, tap **1080p+ / 60**, then **Save** and **Play**. The preset selects 3× internal rendering and Smooth 60. It leaves bloom, shadows, colour grading, depth of field and light shafts as configured. Save applies to the next game launch. **Cancel** discards changes. **Reset** followed by **Save** restores 1×, Original 30 and the original effects. With a controller, use the D-pad and A to select, B to cancel and Start to save.

| Scale | Visible picture before widescreen correction | Relative pixels per image |
| --- | --- | --- |
| 1× | 640×448 | 1 |
| 1.5× | 960×672 | 2.25 |
| 2× | 1280×896 | 4 |
| 2.5× | 1600×1120 | 6.25 |
| 3× | 1920×1344 | 9 |

The original embedded framebuffer has 640×528 pixels. The visible 448-line picture is rendered at the selected scale and fitted to a centred 16:9 rectangle on the Android surface. At 3× the source covers both axes of a 1920×1080 display. The output size follows the system display settings. Texture detail and interface art still come from the imported game.

**Smooth 60** uses the PC renderer’s experimental interpolation. The game continues at 30 updates per second. The renderer tracks camera, geometry and texture transforms and replays draws for an intermediate picture. It can skip a replay at a camera cut or if another frame is waiting. You may see incorrect motion or a flash during transitions. Original 30 disables the extra tracking and replay. The desktop 120 FPS mode relies on a separate presentation path which this Android build does not use.

Test the same busy area for at least 30 seconds after the first visit. The goal is close to **60 out · 30 game**. If it falls short, compare 3× at 30 and 1× at 60 separately. A recovery at low resolution suggests a pixel or memory bandwidth limit. If output also falls behind at 1× while game FPS stays near 30, look at interpolation skips, queue drops, presentation and shader work. Check **Last performance** before the next launch.

### Test Native 60

On the static build with hybrid mode off, open **Graphics**, pick the scale and effects you want to try, then choose **Test Native 60** → **Start test**. This starts a single session immediately. The normal **Save** and **Play** buttons keep the original 30 and Smooth 60 settings. The existing 1080p+ / 60 preset continues to select Smooth 60.

The test uses the PC port’s experimental “60 by the game” timing. It targets one game update every retrace, with no intermediate render. The frame counter is enabled for the trial. Look for **Test save**, close to 60 game and 60 out, and **Interpolated 0.0 FPS** in **Last performance**. At 3× compare the same scene, hilt motion relative to the hand, time to walk a fixed route, attack timing and cutscene audio against Original 30. A device can submit 60 images per second even while a game timer runs at the wrong rate.

**Trial progress is temporary.** Each test copies the current app-private `nand` directory into `native60-trial`. It supplies this copy as the runtime NAND and replaces the previous test copy. A copy failure aborts the launch. Regular Play uses the normal saves. Neither the test mode nor draft graphics options are saved by starting a test.

The private ARM64 translation uses the existing speed and counter instrumentation. The Android game layer selects the 14 timer sites from the PC configuration, halves the simulation step, corrects the extra speed multiply in character movement and gates the title, 2D animation, movie decode and event callbacks to alternate updates. The port’s trigger thresholds, aiming grace and zoom response also account for the faster loop. The original engine uses a mix of time scales and frame counts. Combat, scripts, the camera and later areas still need testing. Hybrid execution lacks the instrumented static calls, so that combination is blocked.

## Cave highlights and pixel tracing

The internal colour test starts each session in **Highlights**. To compare the same shot, keep **Show FPS and render time** on and tap the FPS strip at the bottom. Each tap changes the colour calculation immediately. The title screen’s illuminated right ledge and wet floor are useful places to look. Switching colours can introduce new shader variants.

| Tap order | RGB calculation |
| --- | --- |
| Highlights (default) | Uses Precise and caps positive overflows when converting an RGB register to bytes on perspective materials using normals, tangents or indirect textures. |
| Original | Uses the original shift-based calculation and byte wrapping. |
| Precise | Uses the original byte wrapping and expresses the 3-D RGB interpolation as two nonnegative weighted products with explicit rounding. |
| Highlights | Returns to the default for comparison. |

The overflow guard is experimental. Some effects may depend on wrapping. The comparison leaves signed accumulator inputs, negative wrap, alpha calculations, and orthographic HUD and post-processing draws on their original rules. No brightness filter is applied to the screen.

If a patch remains, hold the FPS strip until prompted. Keep the camera steady and tap the spot. The controls temporarily hide so a spot underneath a button can be selected. The game may pause briefly while the renderer samples one frame. Choose **Copy** in the trace dialog for a short text report. Tap the prompt instead of the picture to cancel. A trace captures a 5×5 region in GPU memory and reads it once, retaining only the text report in memory. It has no image export or network transfer.

The trace lists changed colours, a possible contributing draw, its shader state and the relevant 3-D surface if it differs. The selected pixel can move by two texels per axis to pick up a nearby dark or blue speck. The report identifies both positions and warns if more than 4,094 events occurred. A candidate is a diagnostic lead. The traced frame is the next complete frame, so movement and overlapping effects can change the result.

## Performance on ARM64

Enable **Show FPS and render time** for the overlay. Leave **Direct graphics uploads** on. In a static build, keep **Use hybrid instead of static code** off. Play the same busy area for about 30 seconds. The bottom strip shows frame rate, scale, render time and the active upload method. Smooth 60 shows both output and game rates. Original 30 shows the largest timed stage when it takes at least 1 ms. For a stutter comparison keep the same graphics settings and repeat the route after exiting to the launcher and pressing **Play** again.

**Prepare shaders before play** uses the existing shader cache at startup. The game builds specialisations for the graphics states it has encountered. On each launch it loads compatible binaries, compiles any missing ones from saved sources and draws a small offscreen triangle with each program. A progress label appears for longer starts. A driver update or a large set of new materials can make this take longer.

With fewer than 64 cached sources the device build initially compiles directly. After 96 known program sources it can switch to the background worker within the same session. With an established cache, the worker can start immediately. Repeated draws can use a general shader while compilation completes. See [shader options and recording](device/README.md#playing-and-diagnosing).

### Compare scheduling manually

Use **3× · Smooth 60** with normal **Play**. Leave **Space out late frames**, **Reduce GPU stalls**, **Steady scene transitions** and **Adjust late midpoints** on in **Performance**. To compare baseline scheduling, turn off **Protect short display deadlines** and **Adjust late midpoints**. Both choices keep the new renderer changes. Use the same save, route and shader cache. Watch the same sequence normally in both runs before trying fast-forward in each. Export each run before starting another.

When three fresh interpolated frames arrive within 3 ms after their predicted compositor deadlines, the presenter moves the schedule forward by one refresh. It keeps the current swap time and limits the next planned wait to 20 ms. This experiment requires a matched 60 Hz display with at least 35 ms of predicted compositor latency. A full queue, a camera cut or a recovery breaks the sequence. It can trade a brief delay for more consistent delivery. Check actual display intervals on the device.

The renderer resets stale motion and draw order for tracked objects at a camera cut while retaining texture history for lighting effects. This fixes a test in which the first moving midpoint in a new shot jumped straight to its final pose. It also skips the final clear of the temporary replay framebuffer after the last display copy. The next replay initializes that buffer before drawing.

On a camera cut, the renderer avoids interpolating between unrelated images. When a new shot arrives early with only one picture waiting, the presenter can keep the outgoing shot for one more output interval (about 16.65 ms) so movement can resume sooner after the cut. This can delay the cut itself. An old picture, a late submission or an existing backlog prevents the adjustment. The game clock, resolution and interpolation rate are unchanged.

The presenter keeps at least 15.5 ms between its scheduling decision and the next planned swap even with a short compositor prediction on matched 60 and 120 Hz displays. On a 120 Hz panel, when the current submission is late by a physical refresh and the queue has room, it can move the target one refresh later to avoid a long interval followed by a short one. Android determines the actual display time. Fractional refresh patterns such as 90 and 144 Hz retain their shorter slots.

The renderer submits a real frame to the GPU before the CPU builds its interpolated midpoint. The presenter requests high priority on compatible EGL drivers and falls back to the standard context. If two prior GPU frames are still pending and a new pair would overflow the three-picture queue, the renderer skips that midpoint and tries again on the next update. This can leave one step at 30 fps.

With dedicated presentation, the FPS strip shows **Gap** when the longest measured display interval in a reporting window exceeds 25 ms. A steady swap count can hide a long hold followed by several fast swaps. **Last performance** reports the active timing mode. In the log, `perf: overlap` lists early frame submissions, skips under pressure and context priority. A missing display timestamp leaves the actual interval unknown.

### Capture gameplay for testing

1. For a pacing run choose **3× · Smooth 60** and use normal **Play**. In **Performance** leave **Even frame pacing**, **Dedicated presentation thread**, **Adaptive frame pacing**, **Space out late frames**, **Reduce GPU stalls**, **Steady scene transitions**, **Adjust late midpoints**, **Show FPS and render time** and **Record frame timings** on. Leave **Include game thumbnails** off. Give a familiar busy area a warm-up pass and play for 45–90 seconds, including a steady camera pan, movement and combat.
2. Tap **Mark** next to the FPS strip when something feels wrong. The next picture entering the presentation queue is marked. The preceding history is already available. Multiple taps before a picture arrives combine into one mark. The existing tap and hold gestures on the FPS text still control the colour mode and pixel trace.
3. Return to the launcher and open **Last performance → Export trace → Save ZIP**. Choose a local folder. **Export before launching another game session.** A new launch clears the previous working capture. Saving the ZIP keeps a separate copy. No desktop tools are needed on the phone.
4. For an intermittent visual glitch, first export your timing run. Select **Performance → Record glitch → Play and record** for a separate session. This uses your saved resolution with Smooth 60 and enables timing, dedicated presentation and game thumbnails for this run only. The first **Mark** tap preserves the preceding images and up to 30 more over half a second. At 60 successful captures per second that gives about 2.8 seconds before the tap. Mark as soon as you notice the issue. Wait a second, then exit promptly and use **Last performance → Export trace → With thumbnails**. The timing history continues to roll, and the viewer needs matching picture IDs. Later taps only bookmark timings. Start another recording for another clip.
5. For a predictable issue, **Include game thumbnails** offers a lighter alternative. In normal play tap **Mark** immediately before the action to request a one-second burst. Export with thumbnails as above and turn that option off for timing runs. Choose **Timings only** to omit all pixels.

With timing capture enabled, the dedicated presentation path records the most recent 16,384 queued pictures, about 4 minutes 33 seconds at 60 per second. The file occupies about 4 MiB in private storage. A new surface starts a new segment. On unsupported paths or when storage is unavailable there may be no trace. The trace and the diagnostic log are independent. Capturing timings adds per-picture bookkeeping. For a comparison with recording disabled, switch off **Record frame timings**.

Optional visual capture keeps the last 200 successfully transferred game images. The one-run **Record glitch** option tries to capture each picture at 320×180 until it freezes the clip (about 44 MiB). The saved **Include game thumbnails** option keeps images at 160×90 (about 11 MiB) and attempts one every 300 ms and up to 60 during the second after each mark. Each burst shortens the available history. The renderer reads only its game framebuffer, before Android overlays. It polls a ring of three GPU buffers without waiting for unfinished transfers. Capture can still add GPU and driver work. A requested image may be missing, including at shutdown, and a sampled picture may never reach the display. Judging movement requires checking picture IDs and timestamps. A sparse strip cannot establish that an individual midpoint rendered correctly.

The ZIP contains **frames.bin**, **metadata.txt** and optional files such as **draws.csv** and **scenes.bin**. [Compare draw calls across renderer settings](device/RESTART.md). These hold relative timing data, a session key derived from monotonic time, launch flags, graphics counters, device model, API level, app version and any chosen game images. Names and dialogue may be visible in the images. The export excludes saves, disc files, Android screenshots, audio, controller inputs, raw touch positions and general logs. Nothing is sent automatically. Keep the files private.

### Analyse and replay a recording

These steps run on the development host. Choose a new output directory for each export.

```sh
python3 android/tools/gameplay_trace.py --input /path/to/TLS-Trace-0.5.2.zip --out run052
c++ -std=c++20 -O2 -Iandroid/native android/tools/replay_trace.cpp -lEGL -o /tmp/tls-replay
/tmp/tls-replay run052/frames.bin
```

Open **run052/index.html** locally to step between bookmarks, display gaps, camera cuts, uneven 120 Hz pairs, individual pictures and optional thumbnails. For a rolling clip the viewer starts at the first retained mark and reports how many interpolated images have both adjacent real images. Step backwards to inspect the movement before the mark. The blue series switches between the interval between successive swap starts and the time spent inside each swap. The purple bar identifies a run of at least three invalid interpolated timestamps bracketed by real images with known display times. These spans are counted separately from confirmed display gaps. The session summary compares how soon the next swap followed a valid or invalid midpoint. The Python reader uses the standard library. It also writes a summary, CSV and trace-event JSON. The C++ replay needs Linux EGL headers and a library. No game assets or running GPU are needed for replay.

A picture gets one ID at enqueue, even if the queue later evicts it. The worker adds the dequeue, blit submission, deadlines and window swap times. The asynchronous Android EGL history attaches GPU completion, compositor latch and display results to the original picture by ID. Missing events, surface transitions and uncertain intervals remain separate from known gaps. Render time covers work before midpoint replay and repeats on both members of a pair. Midpoint time is CPU wall time inside replay. Draw, shader, matching and guest wait counters are deltas since the preceding enqueue. Sum them over the pair for a game frame. Missed or rejected matches can be intentional. An isolated count does not diagnose visual corruption.

For each mark, the analyser separates the preceding three seconds from the following second. It reports holds, uncertain intervals and jumps, with a scene label at the longest measured hold in each window when available. A hold lasts more than 25 ms. A cluster contains at least two holds whose successive end times are at most 250 ms apart. The jump view flags multiple picture steps in a 12.50–20.83 ms interval. An intentional scene cut can cause this too. A timing capture alone cannot establish what moved on screen.

#### Trace format

The replay tools support internal test captures as well as public builds. The recording packs extra fields into the picture flags. Bit values 4096, 8192 and 16384 identify the new policy, an early real-frame submission and a skipped midpoint under pressure. Both pictures in a pair can carry the same early submission flag. Values 32768 and 65536 record a nonblocking producer fence check and a pending result. Values 131072 and 262144 indicate verified high EGL priority and two or more prior GPU frames still pending before an eligible replay. Bits 19–24 count texture storage calls up to 63. Bits 25–31 record submitted texture bytes in units of 128 KiB, rounded up and capped at 127 units. Both texture counters reset at enqueue.

Trace format 2 uses 256 bytes per picture. The upper 16 bits of the old input queue depth store activity flags. Low bits record observations since the last enqueue. These include THP decoder calls (1), event updates (2), title updates (4), loading requests including suppressed ones (8), blocking disc read requests (16), camp draws (32), black mask draws (64) and movie updates when task logging is enabled (128). The guest may run ahead of the renderer. No individual flag proves that a cutscene or fast-forward was visible. Presenter flags record transition scheduling (256), an adjusted cut (512), a one-refresh adjustment (1024), midpoint scheduling (2048) and a late midpoint correction (4096).

The upper halves of the previous output depth, width and height store host time spent obtaining decoded texture pixels (including synchronous decoding), allocating texture storage and submitting uploads, respectively. Each is measured in microseconds, capped at 65,535. GPU work can finish later. The upper 32 bits of the previous render duration store submitted texture data in KiB, rounded up. The counters reset on enqueue.

The activity field also records whether short deadline protection is enabled (8192), whether the clock extended a request (16384) and whether EGL explicitly returned an invalid display timestamp (32768). These bits are separate from the picture flags.

Check for the `EV22` tag at header offset 48. In tagged records, the upper halves of the link and learned counts (+144 and +148) carry the low and high halves of the foreground event ID. The high byte of the fallback count (+152) contains flags for sampled state, foreground, fast-forward, eligibility, field and cinematic mode in bits 0 through 5. Bit 31 of the upload size (+244) marks pictures with at least one streamed upload. The updated tools mask these fields only for tagged traces.

The static game thread samples state once per game swap during capture. The render thread records the latest sample at enqueue, which can be ahead of the visible picture. Use the timeline and the ±250 ms event windows to review scene and actual fast-forward changes. They do not establish a button press or the exact scan-out of a scene cut. Older captures lack these samples.

The replay checks the production clock's deadlines, targets and pacing decisions against the captured timing inputs and reconstructs queue evictions. Older recordings lack the extra timing and activity measurements. Picture flag 512 identifies the spacing guard, 1024 marks a spacing adjustment for the next deadline and 2048 marks a recovery. At the beginning of a truncated ring the initial clock phase is an estimate. A separate experiment feeds the recorded arrivals and CPU service costs in presentation order through nine queue-depth and preparation-lead combinations under six timing policies. The baseline uses policy 19. Compare the six **depth 3 lead 3 ms** rows for normal adaptive operation. The results include evictions, adjacent real pictures, queue age and counts of short or long intervals between swap starts. The service sample count limits the number of pictures the model can process. Remaining pictures at the end of a run can still be queued. The boundary count measures midpoints near a predicted compositor deadline. A shift moves the schedule forward after three qualifying midpoints. Neither count measures visible drops. The experiment holds the producer and service costs fixed. Changes to the queue can alter driver and game behaviour on the phone, so the results are hypotheses to test on hardware. The recording contains neither full game state nor a GPU command stream.

### Compare adaptive and fixed frame pacing

Keep **Even frame pacing (Smooth 60)**, **Dedicated presentation thread** and **Adaptive frame pacing** enabled in **Performance**. All three default to on. Use **Play** at **3× · Smooth 60**. Pan through the same busy area for 30–60 seconds once its shaders are warm. Exit to the launcher and use **Last performance** → **Copy report** before launching again. Each launch replaces the previous log. Repeat the route with only **Adaptive frame pacing** switched off. This keeps CPU scheduling unchanged and selects fixed presentation timing. To test the single-context path, turn off **Dedicated presentation thread**.

The Android presenter uses a second OpenGL ES context on a separate thread. It owns the visible window. The SDL thread still handles input and rendering on an offscreen surface. A completed picture moves into an eight-slot texture ring, with GPU fences on both the write and read sides. No more than three pictures wait for the display at once. On the first overflow the worker drops a waiting midpoint if there is one. With adaptive pacing, repeated overflow before the worker can take a picture removes the oldest waiting image. This preserves a consecutive sequence of recent real and interpolated pictures during recovery. The worker can start the final blit up to 3 ms early and still wait until the planned swap time. The worker releases its lock before a window swap so the renderer can continue even when the swap stalls. Both contexts still share the same GPU.

Smooth 60 starts from the original 59.94 Hz output cadence. With adaptive pacing on a panel close to 60 or 120 Hz, the presenter targets every refresh or every second refresh. It refines the estimate over groups of 32 single picture intervals, ignoring long gaps. The game’s NTSC retrace timer can follow that period by up to 50 microseconds per field (about 0.3%). It runs independently of individual swaps so a blocked swap cannot halt the guest clock. The game still advances at roughly 30 updates per second. Other refresh rates, missing compositor estimates and the fixed policy keep the original retrace period.

The dedicated path reports `(adaptive)` for adaptive timing or `(0.13)` for fixed timing. On Android 11 or newer the app requests a compatible refresh rate. Android chooses the actual rate. The **Pacing** entry identifies the path in use.

| Pacing | Meaning |
| --- | --- |
| dedicated + display clock | The worker schedules pictures using EGL compositor deadlines and the current refresh interval. It checks for changes twice a second. |
| dedicated + timer | The worker uses a monotonic clock because reliable compositor estimates are unavailable. |
| even 60 + EGL timestamps or timer | The single-context path handles presentation between rendering passes. A fallback label indicates that dedicated presentation could not start or continue. |
| original 60 | Even pacing is disabled. The older timer, texture copy and display behaviour are active. |
| game retraces | Original 30 or the separate Native 60 trial is active. |

Both even pacing paths request presentation times when supported. The worker bounds recovery after a late swap so it cannot submit a burst of overdue pictures. When the app goes into the background it stops the worker and returns the window to SDL. On resume it checks the new surface before restarting. A device that rejects shared contexts can still use the single-context path. If Android loses the renderer context itself, restart the game.

The shader cache stays on the device. New variants using the general shader skip a redundant driver cache lookup. You can keep a cache from earlier builds. No external shader collection is required.

| Display | Meaning |
| --- | --- |
| Direct | All recorded writes went into persistently mapped GPU buffers. |
| Range | The renderer mapped individual protected ranges. Some retained meshes can still use staged copies. |
| Mixed | At least one buffer used direct writes and another required a fallback. |
| Staged | Every recorded write used the original buffer update calls. |

Exit to the launcher and choose **Last performance** → **Copy report** before launching again. The report retains the longest gap over the threshold across all active samples, with the link count and peak timings from that interval. It summarises up to 20 recent active samples. It also shows the busiest five consecutive samples if their median draw count is over 15% higher than the recent median. This helps separate gameplay from the menus. **Copy last log** includes more diagnostic detail if the game stops unexpectedly. Each game launch replaces the previous log.

Existing preferences carry over. Changes in **Performance** apply to the next launch.

| Setting | Effect |
| --- | --- |
| Allow JIT in hybrid mode | In hybrid mode, translate frequently executed PowerPC blocks to native ARM64. Switch off to compare the interpreter or investigate a crash. |
| Direct graphics uploads | Try persistent mappings and then short range mappings after testing the driver. Switch off if you see graphics corruption or a driver crash. |
| Show FPS and render time | Show an unobtrusive readout. Logging continues even when the display is hidden. |
| Batch graphics calls | Merge complete contiguous primitives and submit separate strips together when the driver advertises EXT multi-draw. Turn off to restore per-piece submission. |
| Primitive restart | On by default. When **Batch graphics calls** is on and EXT multi-draw is unavailable, combine compatible strips with restart indices. The renderer can still submit individual pieces if the driver or buffer cannot handle a group. |
| Prepare shaders before play | On by default. Warm known shaders at launch. Static play compiles new materials on first use when the cache is sparse. |
| Even frame pacing (Smooth 60) | On by default. Schedule interpolated output on a steady clock. Original 30 and the Native 60 trial use game retraces. |
| Dedicated presentation thread | On by default. Requires Smooth 60 and even pacing. Turn off for the single-context comparison. |
| Record frame timings | On for a fresh static install and off for a fresh hybrid install. Requires the dedicated thread. Keep a rolling file for export from Last performance. |
| Include game thumbnails | Off by default. Requires recording. Adds a short history of low-resolution game images and enables marked bursts. |
| Adaptive frame pacing | On by default for the dedicated thread. Controls display rate matching, early blits and recovery after repeated queue overflows. |
| Space out late frames | On by default with adaptive pacing. Spaces out submissions after a late frame. |
| Reduce GPU stalls | On by default with late frame spacing. Submits real frames before building midpoints. |
| Steady scene transitions | On by default with Reduce GPU stalls. Can hold the outgoing shot for one extra output interval. |
| Adjust late midpoints | On by default with Steady scene transitions. Adjusts the schedule after three consecutive late midpoints. |
| Protect short display deadlines | Extend short compositor requests at the matched 60 Hz rate. Enabled by default. |
| Optimise scene changes | Reuse the single replay target and stream eligible texture bursts. Enabled by default. |
| Use hybrid instead of static code | Available in a static APK only. Off by default. When checked, the JIT option selects the CPU mode used for comparison. |

To compare static and hybrid code, change only **Use hybrid instead of static code** and replay the same stretch. The JIT setting affects only hybrid mode. Change one setting at a time. Keep resolution and frame mode fixed for comparisons. Widescreen output and VSync stay enabled. Choosing the interpreter retains the native matrix routines.

### Interpreting the log

The startup lines beginning with `shaders:` and `pacing:` identify the active paths. The warm-up count includes the general shader. The timing line reports the longest gap between distinct completed window swaps, the longest individual swap and the longest shader lookup including linking. It counts gaps over 25 ms in both 60 FPS modes and over 50 ms in Original 30. These measurements describe app submissions. Physical display timing can differ. The maxima can occur on separate frames. `learned` counts new shader variants and `fallback draws` counts draws using the general shader. The startup links are separate from links during play.

The cadence line measures completed swaps of distinct images, excluding repeats and resetting the clock on app backgrounding or resume. **Uneven** is the share more than 25% earlier or later than the target interval, which is 16.68 ms in both 60 modes and 33.37 ms in Original 30. **Mean error** averages the absolute timing difference in milliseconds. A lower value means more regular delivery. **Peak queue** counts waiting pictures. The dedicated path evicts a picture before adding a fourth. **Scheduled** counts successful EGL timestamp requests. The compositor can still display a picture earlier or later than requested.

The `perf: display` line in Smooth 60 uses Android’s display-present timestamps. Each window owner requests the frame ID before a swap. Starting four swaps later it queries up to two older IDs per swap, with no blocking wait. **Display** shows the percentage of uneven intervals, gaps longer than 25 ms, the worst gap and mean absolute error. **App swaps** reports the timing of the app's completed swaps separately. The two data sets can cover slightly different pictures. **Missing timestamps** counts unusable or expired records, which can include undisplayed frames. **Thread drops** counts queue evictions by the dedicated path and is already included in total drops. If no intervals are available, the report says **Display timing unavailable**. A reported refresh rate describes compositor timing. The timer label means no estimate was used.

**Longest screen gap** uses the frame ID of the picture that ended the longest measured gap over 25 ms. The `perf: hitch` line identifies a real or interpolated picture, queue depth when taken, time spent waiting in the queue, how late the worker started relative to its deadline, and the duration of this swap and the preceding swap. Optional GPU and compositor latch leads indicate how far ahead of display those events completed. Negative lead fields are unavailable and omitted from the launcher report. These are observations of one picture. A delayed display interval can also reflect a missing timestamp or an earlier stall.

The `perf: pairs` line counts scheduling adjustments, clock recoveries, and the availability of interpolated display timestamps. The longest run counts consecutive invalid results for interpolated pictures, ignoring intervening real pictures. It can continue across reporting windows. The offline report additionally checks the surrounding real timestamps before flagging a run.

The adaptive path reports its matched output frequency in `perf: sync`. A zero value means independent NTSC timing. Prepared pictures finished the submission of the blit early enough to wait for the swap deadline. Consecutive skips count repeated overflow evictions before the next dequeue.

A line starting with `perf:` covers roughly one second. Times are wall milliseconds per completed game frame, or totals for an empty interval. The game rate counts completed XFB frames. Render and present times are totals per game frame across both passes in Smooth 60. Showing the same image twice never increases this count. `render` covers renderer command execution, including driver stalls. `present` measures presentation, including swap waits. In dedicated mode this work runs in parallel with rendering. `readback` covers synchronous GPU reads. `queue` and `idle` are guest thread waits. The threads overlap, so adding the values cannot predict frame time. `CPU app` includes all process threads and can exceed 100%. `CPU render` is the renderer thread's share of one core. `ARM64 blocks` is the cumulative number compiled, including unpublished blocks. A value of zero is expected with static code. It does not measure the share of guest instructions accelerated.

For ARM64, a second line reports the time spent in shader lookup and compilation, render state changes, uniforms, texture binding, vertex submission preparation, graphics calls, framebuffer copies and texture uploads. In Original 30 the HUD can show the largest measured component alongside total renderer time. These are wall times on the renderer thread. State, uniforms, texture binding, vertex preparation and draw timings are estimates based on rotating one-in-eight sampling. Shader lookup, copies, uploads and overall renderer timing remain fully measured. Driver stalls count towards the call that blocked. Other work such as command decoding can fall outside the named sections. Batching counters only include multi-piece groups and count API calls at the driver boundary. A driver can split them again.

A third line beginning with `perf: streams` separates fallback upload calls and uniform buffer binding from the surrounding stages. The byte count includes all paths. The transfer timer measures only fallback operations. Direct stores remain part of the stage timings. Avoid adding these nested costs to total render time.

The `perf: output` line counts distinct pictures handed to successful swaps. The middle rate is the interpolated portion of that total. Repeated swaps and keep-alives are excluded. Actual display scanout depends on Android. Drops count pictures evicted from the presentation queue. Behind counts skipped replays due to backlog, while cuts count skipped camera transitions. At each game frame boundary the renderer also polls earlier GPU fences without waiting. Pending counts checks with unfinished prior work. Peak is the most prior fences pending, capped at four. Driver buffering can affect both values. Neither gives a GPU duration or a count of missed refreshes.

In a Galaxy S25 Ultra sample from an internal static build, shader parameter updates took 317.2 of 325.9 ms per frame. All three persistent buffers had fallen back to staging with error `0x0500`. The old code could report an allocation failure when only a subsequent query failed. The new path tests allocation and mapping separately. This fixes a reproducible setup issue. On the same phone, internal build 0.7 reported three successful coherent mappings and a median of 30 FPS with about 5 ms of render work in the supplied log. The 22.2 FPS interval included 14.3 ms per frame of shader work. These were different gameplay samples. Audio drop warnings are rate-limited to preserve useful log lines. Playback and game timing are unchanged.

### Implementation notes

* `native/arm64.cpp` emits bounded, in-memory blocks after eight visits. The translator supports common integer, floating-point, paired-single and RAM operations and counted loops. It verifies a snapshot before execution, checks for pending interrupts at translated loop back-edges and leaves hardware access, system operations, unsupported instructions and calls to WiiKit and its interpreter. The shared guest CPU runs under WiiKit's existing single-thread scheduling baton. RAM and code storage are separate. The cache reserves 48 MiB for code plus 12 MiB for snapshots and uses a sparse lookup table. Code pages transition from writable to executable once. No executable files are saved. If executable memory is unavailable the interpreter continues.
* `tools/natives.cpp` adds ARM64 NEON implementations for matrix concatenation and matrix-vector transforms with the same single-precision rounding steps as the desktop versions. The launcher enables matrix tracking for Smooth 60 only.
* `native/gles.cpp` checks the extension, function pointer and coherent buffer behaviour before attempting direct writes. If persistent mapping fails, dynamic vertices and shader blocks can use unsynchronised range writes in fence-protected space. Retained meshes use ordinary staged copies on fallback. Rejected range maps revert to staging, and a failed unmap restores the entire shadowed buffer. Streaming avoids repeated per-draw buffer uploads on compatible drivers. Reuse of the existing ring buffer quarters is guarded by GPU fences.
* **Run diagnostics** executes a synthetic translated block on supported ARM64 devices when acceleration is on. It uses the original staged path for its graphics checks. A pass verifies individual components and does not predict game speed.

## Optional touch controls

Open **Settings → Controls** or **Pause → Controls**. Turn on **Swap X/Y on controller** for Xbox-style X on the left and Y on top. You can independently enable **Swap A/B on controller** for A on the right and B on the bottom. The touch layout stays the same.

| Launcher choice | In the game |
| --- | --- |
| **Auto** (default) | Touch controls appear on a phone. A detected gamepad or a deliberate gamepad input hides them. Tap the display to show them again. |
| **On** | The overlay appears even with a controller attached. Both inputs work together. |
| **Off** | Use only the physical gamepad. To re-enable touch, open **Controls** while paused. |

In Auto or On, tap the eye at the top centre to hide the overlay. Tap anywhere to restore it. That first tap sends no button press. The settings preview always shows the buttons, even in Off mode. The preview is local to the launcher and needs no disc. Use Android Back during play to pause.

The lower sticks control movement and camera. Drag the D-pad for diagonals. A is the lower confirm button, B is cancel, X is above and Y is on the left. L, ZL, R, ZR, − and + are across the top. Each finger has its own control. A finger can slide between face buttons. The shoulders stay pressed until the finger lifts. The game retains the upstream aiming and trigger mappings. Haptics follow the device's system settings.

The portable runtime presents a Classic Controller on player one even before a frame has rendered. WiiKit can deliver its delayed KPAD connection and extension callbacks with no physical pad. Hiding the overlay or disconnecting a gamepad keeps the same player connected. Touch and gamepad buttons are combined, and the stronger input drives each stick independently. A short press remains available until the next valid player-one KPAD sample. Losing focus, pausing, hiding or cancelling clears touch input. The raw motion history is never stored.

## RVZ reader

`native/rvz.cpp` follows WiiKit’s `rvz.py` and the [Dolphin RVZ format](https://github.com/dolphin-emu/dolphin/blob/master/docs/WiaAndRvz.md). It reads the Wii DATA partition’s stored payload, decompresses one group at a time, handles packed filler runs, and writes only the files used by the runtime. It uses 64-bit file offsets and does not construct a temporary ISO. Supported forms include Zstandard, bzip2, LZMA, LZMA2 and uncompressed RVZ. Supported chunk sizes follow the RVZ format from 32 KiB through 32 MiB. Invalid paths, truncated data, wrong regions and unsupported game revisions fail before the staging directory can replace a working installation. The checks do not authenticate every byte of a disc image.

## How the hybrid APK works

The desktop project normally translates the user's PowerPC program to C++ and compiles that into a binary on the PC. The portable APK contains the open-source runtime, a new PowerPC interpreter and a small diagnostic program. The interpreter reads the imported executable through WiiKit’s existing loader. No Android compiler, Internet service or app update is needed to import your game.

`native/step.cpp` executes individual Gekko instructions with WiiKit’s register, memory and I/O helpers. `native/portable.cpp` handles guest branches, interrupt polling and native function overrides. `native/symbols.cpp` combines known addresses for the verified US build with exported names and conservative runtime matching. Some optional callbacks may remain in guest code. The hybrid mode dispatches branches in C++ even when the ARM64 translator runs the preceding block. The APK contains no retail game code. The ARM64 translator works alongside this interpreter. This build uses the existing fallback audio resampling and has no external boot ROM fonts.

## Prepare a private static build from an existing import

1. Open a hybrid installation with a verified import and select **Settings → Game files → Export static build inputs**.
2. Select **Save ZIP** and choose a local folder. The archive `TLS-Static-Inputs.zip` contains only `sys/main.dol` and `files/LastWorld.sel`. The first contains the original executable and the second supplies symbol names. Keep the archive private. No automatic uploads take place. Generating this ZIP leaves the running app unchanged.
3. Build a private APK from that archive using the command below. The static launcher uses a separate ID from the hybrid launcher and earlier static builds. A new install requires its own RVZ import.
4. Open **Performance** in the static build to compare the hybrid path against the compiled one. Use the same save and settings. The first log line for a static launch identifies `static NDK translation`. Static dispatch uses WiiKit’s generated functions and hook table. The hybrid engine remains available for a separate launch and synthetic diagnostics.

## Standalone diagnostic for developers

1. Install `TLS-Probe-arm64-v8a.apk` and open **TLS Probe**. No disc or file permissions are needed.
2. Wait for the memory, audio and graphics results. The audio check opens a stereo stream silently. The graphics checks run offscreen and report their pixel comparisons as text.
3. Press a face button, move a stick past halfway and squeeze a trigger. The controller line should show the last input. Press **Copy report** to capture the result, or **Close** to exit.

A pass means the device can run the synthetic PowerPC function, allocate the guest memory and render the test geometry. The probe contains only a small generated test program. Copying game files into its folder will not turn it into a game build.

## Optional developer builds on a PC

Run all commands from the project root. GitHub’s **Source code (zip)** for the release includes the needed upstream sources and pinned SDL and compression source archives. The builder stages WiiKit and applies the runtime patches automatically.

The tested host is Linux x86-64. WSL2 can use the Linux tools on Windows. Keep the checkout and build under a short path. Install Git, Python 3.12+, JDK 21, a C++20 compiler, zlib development headers, Android SDK Command-line Tools, CMake 3.22+ and Ninja. Host tests also use the system Zstandard library. The Android SDK Manager can supply CMake and Ninja together.

```sh
sdkmanager "platforms;android-36" "build-tools;36.0.0" "ndk;28.2.13676358" "cmake;3.22.1" "platform-tools"
export ANDROID_HOME="$HOME/Android/Sdk"
export JAVA_HOME=/usr/lib/jvm/java-21-openjdk-amd64
export PATH="$ANDROID_HOME/cmake/3.22.1/bin:$ANDROID_HOME/platform-tools:$JAVA_HOME/bin:$PATH"
python3 android/build.py --rvz "/path/to/your-game.rvz" --jobs 4
```

Adjust the SDK and JDK paths to your installation. `ANDROID_NDK_HOME` can override the NDK path. The script uses CMake, Ninja and SDK packaging tools directly. It signs the local APK using a development key. The optional hybrid preview checks use `bash android/tests/public.sh`. The table below covers the developer variants built by `android/build.py`. For the on-device installation package, follow [Rebuilding the release](device/README.md#rebuilding-the-release).

| Mode | Output under `build/android/` |
| --- | --- |
| `--public` | `public/arm64-v8a/TLS-Preview-0.5.2-arm64-v8a.apk` |
| `--public --release` | `public/arm64-v8a/TLS-Android-0.5.2-arm64-v8a.apk` |
| `--portable` | `portable/arm64-v8a/TLS-Portable-0.5.2-arm64-v8a.apk` |
| `--rvz /path/to/your-game.rvz` or `--portable --static-inputs /path/to/TLS-Static-Inputs.zip` | `static-portable/arm64-v8a/TLS-Static-0.5.2-arm64-v8a.apk` |
| Default diagnostic | `probe/arm64-v8a/TLS-Probe-arm64-v8a.apk` |
| `--abi x86_64` diagnostic | `probe/x86_64/TLS-Probe-x86_64.apk` |
| `--game /path/to/game` | `private/arm64-v8a/TLS-Private-arm64-v8a.apk` |
| `--host-test` | `host/runtime/wiiboot` and `host/es-tests` |

`--install` installs and starts the selected build through ADB. Use it only with the intended test device connected. Set `ANDROID_SERIAL` to select one device if several are attached. Without `--install`, the build stays on the PC. Native Windows builds and WSL USB passthrough remain untested.

## Private ARM64 compilation with the portable launcher

Use a local, unmodified US RVZ. The host reader shares the Android parser. It writes only the original executable and symbol table to a temporary directory during generation.

```sh
python3 android/build.py --rvz "/path/to/your-game.rvz" --jobs 4
```

If a hybrid install already exported the compiler inputs, use this alternative command.

```sh
python3 android/build.py --portable --static-inputs "/path/to/TLS-Static-Inputs.zip" --jobs 4
```

Alternatively use `--portable --game "/path/to/game"` with a complete extraction. The build checks the executable revision and export table, runs WiiKit on the host and uses the NDK to compile the generated C++ into the app. It verifies required hooks and checks the disc callbacks as a group. The input ZIP is unpacked temporarily. Generated and compiled code remains under `build/android/` and must stay private. `--install` with `--portable` installs the APK without copying any game files over ADB.

**Signing matters.** Keep `build/android/debug.keystore` across your own builds. The repository excludes credentials. A new key cannot update an existing installation signed by a different key. Uninstalling will erase imported files and saves.

## Separate developer build without the portable launcher

Start with your own **USA SLSEXJ** release, already extracted by the upstream desktop SETUP. Point the build at the folder containing `sys/main.dol`, `sys/boot.bin`, `sys/fst.bin` and `files/LastWorld.sel`. A desktop SETUP installation calls this folder `game`. The manual desktop build uses `build/extract`.

```sh
python3 android/build.py --game "/path/to/game" --sys "/path/to/Dolphin/Sys" --jobs 4 --install
```

The optional `--sys` argument enables matching against Dolphin's `totaldb.dsy` and transfer of its free font and DSP files. The script validates the disc ID and SETUP's executable CRC, generates C++ on the host, applies the upstream timing patches, and cross-compiles it with the NDK. The first compile can take a while. Check `build/android/private/translate.log` if translation fails.

**Keep the private APK local.** It contains code generated from your disc. The roughly 5 GB extraction stays separate. With `--install`, the script also transfers the extraction, symbols, default A-confirm controller mapping and optional fonts into the app's external files directory. The app uses a different package ID from TLS Probe. If building in WSL without USB access, omit `--install`, install the private APK on the handheld, open it once and copy the folders below over USB.

| Contents | Path beneath `Android/data/org.laststory.nativeport/files/` |
| --- | --- |
| Extracted game | `game/sys/`, `game/files/`, `game/disc/` and root metadata files in `game/` |
| Optional Dolphin files | `fonts/font_western.bin`, `fonts/font_japanese.bin`, `fonts/dsp_coef.bin` |
| A-confirm mapping | `keys.txt` copied from `config/keys-confirm-a.txt` |
| Optional diagnostic names | `symbols.tsv` from `build/android/private/generated/` |
| Native output | `logs/latest.log` |

Saves use the app's private `files/nand/` directory. Shader binaries use its private cache. Keep `build/android/debug.keystore` when rebuilding so updates retain the same signing identity. Uninstalling deletes the app's saves and app-specific files. The portable launcher supports [save transfers](SAVES.md).

## Shared architecture and limits

* `build.py` stages WiiKit `241ab87091571df299196d1064eb2791d111eeed` under `build/android/stage/`, applies the PC patch and then `android/wiikit.patch`. The checked-out submodule and desktop targets stay untouched. Android uses SDLActivity, `libSDL3.so` and `libmain.so`. Linux code remapping and the desktop crash handler are disabled on Android.
* `native/gles.cpp` implements the renderer's needed desktop operations with ES bindings, explicit uploads and a depth readback compute shader. `native/shaders.cpp` translates generated GX and fullscreen shaders to GLSL ES 3.20. It remaps clip depth and implements per-texture LOD bias. Integer viewport rounding, the single-source blend approximation and partial colour logic operations may cause visual errors.
* Fresh Static installs use 3× and Smooth 60. Fresh Hybrid installs use 1× and Original 30. Both use 16:9 and automatic touch controls. Only the separate developer build without the launcher requires a physical gamepad. The launcher offers fixed scales and optional 60 FPS interpolation. Automatic scaling and desktop helper processes are unavailable. The launcher supports [HD texture packs](#hd-texture-packs). The portable build imports RVZ files and extracted folders. Startup compilation, synchronous fallback, readbacks and driver work can stall. An unrecoverable EGL context loss requires restarting.
* File selection, diagnostics and app-specific data directory follow the approach of [Lost Odyssey Recomp](https://github.com/freefrank/LostOdysseyRecomp). This implementation uses WiiKit's existing GX renderer with OpenGL ES.

## Verification and next milestone

### Offline regression tests

The private benchmark directory is under `build/android/qa` and excluded from Git. With it in place, the following two commands cover an iteration and a full pre-release run, respectively.

```sh
bash android/tests/qa.sh --quick
bash android/tests/qa.sh
```

Both commands rebuild the host runtime and run real GLES draw commands under Mesa. The new motion test uses a synthetic six-shot sequence. It checks the positions of two independently moving objects against the authored poses at 3×, including the first moving picture after a cut during backlog. A separate stationary-camera check puts the same model at the far side of the view after a skipped replay. Blending the two instances would draw an object crossing empty space. The suite checks the final window through horizontal and vertical pixel samples. It covers 110 real and 97 interpolated pictures.

The timing test has two parts.

1. Reproduce recorded scheduling decisions and eviction choices exactly. The beginning of a wrapped ring can require a phase estimate. The tool reports that count. Missing checks fail the comparison.
2. Compare the selected scheduler to frozen results on each original workload and 30 deterministic runs at each of ±0.25, ±1 and ±2 ms of arrival jitter. Both members of each frame move together and stay in order. The replay holds CPU costs and swap blocks fixed, with three queue slots and a 3 ms preparation lead. It cannot generate new GPU costs or predict display FPS. The early end of the captured service schedule leaves some pictures unprocessed.

The first two table columns aggregate the original workloads. Peak gap and 95th percentile queue age use the worst run. Other rows sum counts or times. The final two columns count lower and higher results across the perturbed runs. Lower values usually indicate fewer disruptions. Examine remaining pictures alongside drops to avoid mistaking a shorter simulation for an improvement.

- Late means over 25 ms, severe over 42 ms and short under 11 ms between swap starts. Excess sums time beyond 16.683333 ms in gaps over 25 ms. Cut metrics include both sides, counting a shared gap once.
- Boundary counts midpoint submissions 0.5 to 2.5 ms after a predicted compositor deadline on deeply buffered 60 Hz surfaces. These are possible risk windows. The trace cannot prove a frame missed scan-out from this number.
- A historical mismatch, an invalid or changed workload, or an increase in drops, real drops, remaining pictures, severe intervals, severe cut intervals or short intervals on any original workload stops the run. A rise in a secondary metric or deterioration in over half the runs in a stress band on one recording returns a separate review status (2). These conservative thresholds help triage changes. Use the raw values to investigate small differences. A pass establishes regression coverage only.

To initialise a separate private benchmark, place each run's `frames.bin` from the trace ZIP under a unique name ending in `.bin` in `build/android/qa/inputs`. Freeze once on the reference checkout. Never regenerate a reference from the candidate being evaluated. The comparison keys the results by file digest and rejects duplicate, missing and changed recordings. Keep this directory private. For an alternate directory set `TLS_QA_DIR` for the shell suite.

```sh
python3 android/tools/qa.py --policy 19 --freeze build/android/qa/reference19.json build/android/qa/inputs/*.bin
python3 android/tools/qa.py --against build/android/qa/reference19.json build/android/qa/inputs/*.bin
```

The offline suite requires no game assets or connected phone. It cannot verify actual gameplay, touch feel, sustained thermals, device-specific driver or compositor behaviour. Keep a new phone capture for device-specific questions that survive local tests.

### Individual checks

```sh
python3 -m unittest discover -s android/tests
python3 android/build.py --portable --host-test
bash android/tests/gles_stream.sh
bash android/tests/render_options.sh
bash android/tests/profiler.sh
bash android/tests/shader_warmup.sh
bash android/tests/presenter.sh
bash android/tests/interpolation.sh
bash android/tests/trace_scenes.sh
bash android/tests/gameplay_trace.sh
adb logcat -s TLSRuntime SDL AndroidRuntime
```

The Linux host test needs a C++20 compiler, EGL and OpenGL ES development headers and Mesa software rendering. It runs the recompiled four-instruction fixture through WiiKit, then exercises shader linking, actual GX command decoding, an indexed quad, scissoring, colour and depth readback, buffer reuse and preservation of renderer bindings. In portable mode it additionally boots a synthetic DOL from a temporary folder, executes branch and hook fixtures and tests the symbol lookup and instruction decoder. The host audio driver is a dummy. `tests/native-check.cpp` can also be linked against the probe libraries for an Android shell test without an Activity.

The `render_options.sh` suite exercises the production display clock and queue policy with a simulated compositor, synthetic jitter and swap delays. It also checks 295,000 geometry matching decisions against the original full scan. For an isolated CPU benchmark, use the compile command at the top of `android/tests/draw_match.cpp` and run the binary with `--bench`. The profiler script extracts the timing code from the staged renderer and compares clock reads on a synthetic draw workload. These tests require no disc.

The threaded Mesa tests use two real EGL contexts, 1920×1344 source textures, a forced swap stall, queue overflow, pixel checks, simulated surface replacement and failure recovery. The GX replay test checks seven real and five interpolated pictures on a 2340×1080 surface with a simulated SDL pause and resume, followed by a return to single-context presentation. Mock EGL tests cover compositor estimates at 60, 90, 120 and 144 Hz, refresh changes, timestamp delays and unavailable events. A physical Android run is needed to establish visible smoothness and latency.

The graphics tests round-trip 480 valid launcher configurations and test all 2,048 native flag combinations including the one-launch trial bit. Save tests cover a new game, a populated save, trial writes, repeated launches, symlinks and failed copies. Timing tests compare all timer IDs against `config/counters60.txt` and exercise retrace, event, trigger and speed behaviour across mode changes. They also exercise queue saturation, marker errors and recovery. The Mesa interpolation test checks pixel positions and final blits in all ten scale and frame mode combinations, including duplicate presentations, queue wraparound and recovery from a simulated backlog. Separate process launches check first use, recovery from damaged source, startup compilation, binary reuse and the synchronous option. The warm-up test checks scratch draws and binding restoration. Synthetic clock tests cover pacing, stalls, queue pressure and gaps across reporting intervals. Additional tests exercise the original texture transfer and legacy blit under queue pressure, a presentation between passes, timestamp extension failure and resumption, reuse of draw matching storage, and uneven intervals with a normal average rate. The optional `--bench` argument to a release build of `tests/draw_index.cpp` measures the seven lookup tables on synthetic draw sets. These tests do not benchmark device performance.

The colour tests compare the high-precision path with an independent integer reference across 1,572,864 RGB samples. They cover both GX shader generators, signed input, positive overflow and alpha. The pixel-history tests include a clear followed by a post pass, non-default GL state and over 4,096 draw events. The renderer tests check 1,024 pixels after four buffer passes. To test range mapping, rerun the host ES test with Mesa’s `MESA_EXTENSION_OVERRIDE=-GL_EXT_buffer_storage` and `TLS_EXPECT_COHERENT=0`. The separate streaming test uses a GNU-compatible linker to simulate failures at allocation, mapping and unmapping. It also checks the real runtime buffer sizes.

The Java touch fixture exercises pointer reordering, four simultaneous inputs, button sliding, radial movement, cancellation, safe areas and 18 combinations of resolution and size. The native portable test registers synthetic PowerPC connection and extension callbacks, checks WPADProbe, WPADRead and KPADRead, simulates taps between polls and checks that a gamepad and touch controls coexist.

The portable host test also builds `rvz-test` and runs `tests/test_rvz.py`. Install the system zlib development files and a host Zstandard library for these tests. The synthetic images exercise all five supported compression modes, packed and zero groups, data crossing group boundaries, offsets past 4 GiB, cancellation, wrong revisions and malformed inputs. The test-only reader accepts a fixture checksum. The Android reader always checks the fixed US executable revision.

Additional CPU tests use only synthetic code. With the Android NDK toolchain on the PATH, the following builds two standalone ARM64 tests. Run the binaries with QEMU user mode or on an ARM64 test device.

```sh
aarch64-linux-android28-clang++ -std=c++20 -O2 -ffp-contract=off -static -Iwiikit/runtime tools/natives.cpp android/tests/matrices.cpp -o /tmp/matrices
aarch64-linux-android28-clang++ -std=c++20 -O2 -ffp-contract=off -static -DTLS_DISPATCH_TEST -Iwiikit/runtime -Iandroid/native android/tests/arm64.cpp android/tests/performance.cpp android/native/step.cpp android/native/portable.cpp android/native/arm64.cpp -o /tmp/dispatch-test
qemu-aarch64 /tmp/matrices
TLS_BENCH=1 qemu-aarch64 /tmp/dispatch-test
```

The following test uses a generated four-instruction program from `--portable` and aborts if any call reaches the interpreter.

```sh
runtime=build/android/stage/wiikit/runtime
gen=build/android/probe/generated
aarch64-linux-android28-clang++ -std=c++20 -O2 -ffp-contract=off -static -DTLS_PORTABLE -ffunction-sections -fdata-sections -Wl,--gc-sections -I"$runtime" -Iandroid/native android/tests/static_dispatch.cpp "$gen"/{recomp_000,table,hooks}.cpp "$runtime"/{mem,core}.cpp -o /tmp/static-test
qemu-aarch64 /tmp/static-test
```

The dispatcher harness compares register and memory results with the reference stepper, checks interrupt and memory guards, exercises native hooks and a 128-deep guest stack, then optionally times four kernels. The numbers under QEMU include emulation overhead and should only be used for regression testing. A retail scene on a phone is the next benchmark. Only share diagnostic text, excluding game data, private builds and signing keys.

## Licence

See the [distribution checklist](../DISTRIBUTION.md) and [toolchain licences](device/toolchain/README.md).

Android additions are distributed under the project's GPL v3 licence. See `LICENSE`, `licenses/` and `wiikit/LICENSE` for upstream terms. SDL 3.2.24 is distributed under its zlib licence in the included source archive. The RVZ reader uses Zstandard 1.5.7 (BSD), bzip2 1.0.8 and the public-domain LZMA and LZMA2 decoding files from 7-Zip 25.01. Their notices are included at `assets/rvz-licenses.txt` in the APK. The APK includes the project, SDL and MIT notices at `assets/notices.txt`. The original sword, crescent and ribbon illustration was generated for this fork and contains no extracted game artwork. The game belongs to its respective rights holders.

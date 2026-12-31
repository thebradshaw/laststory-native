# Android 0.49.2 shadow replay

> Historical test notes. For the released fix and current instructions, see [0.49.3 player shadows](SHADOW493.md).

This private build keeps 0.49.1 motion behaviour and adds a local diagnostic for the shadow that vibrates during the bridge run. It records numerical data about the shadow transforms and projection so the same motion can be studied offline. The recording contains no images, game audio or saves. Nothing is sent automatically.

## Install over the existing release

1. Save and exit the game. Keep the existing app, saves, import and cache in place.
2. Extract the kit on the Windows PC that holds your release key. Run **Sign-LastStory-0.49.2.cmd** and enter your existing key password locally.
3. After **Signed and verified**, transfer **The-Last-Story-Native-0.49.2-arm64-v8a.apk** to the Odin and install the update. Keep your keystore, password and unsigned installer on the PC.
4. Let the launcher finish updating. It can relink a valid ARM64 object cache. If the cache is unavailable, it may need to compile again.

Version code 53 uses the public package ID. Android usually blocks installing lower version codes over it.

## Record one bridge run

1. Use ordinary **Play** with **Smooth 60**, **Improved motion interpolation**, **Interpolate character shadows** and **Interpolation refinements** enabled. Keep your existing resolution, HD textures and shadow quality.
2. Run along the bridge for about four seconds. The replay records automatically. You can skip the Record menu and Mark button.
3. Pause during the run, then choose **Return to launcher → End session**. Before starting another session, choose **Settings → Advanced → Save shadow replay → Save ZIP**.
4. Save and share just **TLS-Shadow-0.49.2.zip**. No separate video or performance report is needed.

## Source

Apply **Shadow-0.49.2.patch** once at the root of an unmodified [v0.47 source tree](https://github.com/JS-linger/last_story_android_port/releases/tag/v0.47). It includes the earlier 0.48, 0.49 and 0.49.1 changes. The numerical capture code lives in `android/native/shadow_capture.h` and `android/native/shadow_replay.inc`. The launcher exports it through `android/java/ShadowArchive.java`, and the host tool is `android/tools/shadow_replay.cpp`.

## Why the extra data matters

In the 0.49.1 Odin 3 sample, 3,679 missing-joint and 2,042 rejected-light events led to 5,721 fallback attempts. These produced 1,272 successful blends, 4,440 failures to establish the light transform and 9 missing histories. The 7,267 rigid blends account for the rest of the 8,539 total blends. Those counts span multiple actors and passes. A receiver count of zero means no dedicated texture row was replaced. It says nothing about the number of surfaces showing shadows.

Around 3 seconds into the 1080p recording, patch tracking at one third resolution estimated alternating vertical displacement of roughly −14.5 and +15.0 pixels on the shadow. The bridge moved about +13 pixels on both steps. This is a local estimate for one patch on one run. It does not attribute a render pass to the player.

A controlled test uses a camera moving at the same velocity as a two-joint model. Its shadow marker should remain at screen column 888. With two rigid light references and stable tags, it does. Alternating the shape tag of one rigid reference leaves both attachments moving smoothly, but invalidates its shadow history. The shadow then alternates between 888 and 900. This happens both when the camera palette lacks a joint and when it implies an inconsistent light. The problem can be reproduced without frame drops.

The host-only experiment allows a unique, matching rigid reference with a different tag while preserving the two-owner light agreement test, both endpoint pose checks and exact history for the body. In the synthetic tests the marker returned to 888 on every frame. Shape identity from the material key and length alone is weaker than a full geometry comparison. This hypothesis still needs evidence from the device. The installed renderer uses the 0.49.1 decisions.

## What the capture preserves

Each update includes the adjacent real poses and views, owner and draw identifiers, active palette rows, sampled offscreen passes, geometry comparison outcomes, camera bones, fallback decisions, actual midpoint output and light-reference rejection reasons. Texture projection samples cover up to 28 receiver combinations and 22 model-bearing copies, including the first vertex's selected rows and the observed midpoint binding. Geometry stays on the device. The CPU tool replays numerical caster decisions and matrices. It reads the captured skin-remap results and geometry comparisons. It does not replay pixels, timing, arbitrary new mesh comparisons or the complete GPU pipeline.

The private file has 48 slots of 128 KiB. At 30 moving updates per second this retains about 1.6 seconds. Each update is self-contained. After the ring fills, stationary updates are sampled every eighth tick. An oversized packet first drops optional camera joints, then skips the update if still too large. The launcher reports skipped updates. A new eligible Play session starts a new recording. A session with interpolation off will not refresh the file.

## Desktop verification

After staging the portable Linux host build, run these commands from the source root. Use new output paths for the JSON export.

```sh
bash android/tests/shadow_replay.sh /tmp/shadow-replay
python3 android/tools/shadow_zip.py TLS-Shadow-0.49.2.zip /tmp/shadow-replay --receivers receivers.json > baseline.csv
bash android/tests/shadow_replay.sh /tmp/shadow-trial --anchor-trial
python3 android/tools/shadow_zip.py TLS-Shadow-0.49.2.zip /tmp/shadow-trial > trial.csv
```

The baseline should reproduce the recorded path and active matrices within rounding tolerance. Exit code 1 signals differences, expected for an experiment that changes a decision. Exit code 2 indicates invalid input or unsupported replay data. The trial changes only the temporary host copy of the light matcher. No device files are modified.

Identify the tracked actor from the camera coordinates, motion, joint count and sampled pass before interpreting totals. Check whether its shadow moves in the midpoint and which texture the ground actually sampled. Check rejection reasons for every rigid reference in that pass. A useful change must remove the alternating displacement while preserving the controls for conflicting lights, teleports, ambiguous history and shared texture rows.

The synthetic baseline passed 19 capture and ZIP round trips covering 133 updates and 273 caster draws. The trial changed the two intended alternating-tag cases. The other 17 recordings matched the baseline. No Odin playback or hardware performance measurements were available for this build.

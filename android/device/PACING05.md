# Android 0.5 · Smooth 60 camera test

> Historical test notes. See [0.5.2](PACING052.md) for the released changes and [installation instructions](README.md#installation).

This ARM64 candidate updates the 0.49.3 app in place when signed with the original key. Version code 56 also allows an update from 55. The package, save paths, graphics defaults and translated game object cache format are unchanged.

## One device run

Install the signed APK over the existing installation. Keep your existing import, wait for **Play** and leave the graphics settings as they were in the original recording. With 3× Smooth 60, use ordinary **Play**. Let the scene settle, then pan at a steady speed in each bridge location for about 25 seconds. Watch distant railings and the player shadow, particularly in the second location. Leave the detailed shadow recorder off for this pacing test.

End the session and open **Settings → Advanced → Last performance**. The **Drift compensation** line counts pictures submitted using the new clock. It appears only after the trigger. It does not indicate whether Android accepted a refresh rate request. Compare screen intervals and app swaps separately. Save the timing ZIP before another run if a hitch remains. No screen recording is needed.

## Changes

1. On a near-120 Hz panel, repeated compositor estimates can move the predicted phase relative to the game's output. The presenter holds a continuous submission grid after 120 gameplay pictures and at least 48 matching delivered intervals in the last 60 submissions. The operating range is 16.36–16.58 ms. Cuts, incompatible refresh rates, loss of measurements or leaving gameplay release the grid. The game clock retains the previous NTSC tolerance.
2. If Android still reports a roughly 33 ms hold with GPU and latch time to spare, a clean reporting interval can trigger a single 60 Hz fixed-source request on Android 12 or newer. The request allows seamless changes only. Android can ignore it. There is no extra rendered picture, audio retiming or system-wide mode switch.
3. The GLES renderer reuses immutable native and HD sampler states and identical pixel uniform blocks. A bounded table falls back to per-unit samplers. Uniform reuse requires a full byte comparison within the current ring epoch. A 1,024-entry table replaces repeated texture dimension divisions.
4. Ordinary play skips the 6 MiB shadow recording ring and its matrix and receiver copies. Shadow interpolation and the ordinary timing trace remain available. Use [Shadow replay](README.md#character-shadows) for a separate diagnostic session.
5. Japanese voices and HD textures now have standard settings labels. The importers and optional content are unchanged.

## Regression evidence

The queue replay used the recorded enqueue times and service costs. It reproduced the baseline before the clock change. Values below concern app submissions and are independent of the additional Android hint and any GPU savings.

| Odin 3 enqueue window | Midpoints lost, 0.49.3 → 0.5 | 99th percentile swap-start interval | 95th percentile queue age |
| --- | ---: | ---: | ---: |
| First pan, 30–58 s | 8 → 0 | 19.51 → 16.77 ms | 46.56 → 31.48 ms |
| Second pan, 62–90 s | 8 → 0 | 19.38 → 16.76 ms | 47.60 → 29.91 ms |
| Both pans | 16 → 0 | 19.43 → 16.77 ms | 47.09 → 31.29 ms |

Across the entire Odin run, 23 evictions fell to 3. Three early evictions remain. The recording includes approximately 60.68 display opportunities per second for roughly 60 supplied pictures. Some repeated pictures can therefore remain even if the queue is perfect. Only a device run can establish the delivered cadence.

All 139,204 recorded swaps across 21 Galaxy S25 Ultra traces and benchmark passes retained their deadlines, targets and spacing decisions. All 1,890 paired arrival-jitter trials agreed with the old scheduler. The S25 recordings span several earlier app versions.

The host GLES comparison covered 12,000 randomized state changes. A separate warmed six-material loop with four texture units replaced 4,000,000 sampler parameter calls with 400,000 binds over 100,000 iterations. Device frame-time savings depend on the scene and driver. The 48-update Odin shadow capture reproduced all 336 caster rows from the tested 0.49.3 replay, including the 144 corrections relative to 0.49.2.

## Source and tests

The v0.5.2 source includes these changes. The [build instructions](../../SIGNING.md) cover the SDK and signing. With the Linux host dependencies installed, run these commands from the repository root.

```sh
python3 android/build.py --host-test --portable
bash android/tests/source.sh
bash android/tests/render_options.sh
bash android/tests/presenter.sh
bash android/tests/interpolation.sh
python3 android/device/build_device.py
```

The host tests include synthetic drift, missing timestamps, rate changes, cut recovery, disabled adaptive pacing and sampler and uniform reuse. Private device captures are excluded from the repository.

# Interpolation checks and playback in 0.38

## While playing

Use ordinary Play with Smooth 60, Improved motion interpolation and the dedicated presentation thread. With **Record frame timings and motion samples** enabled, the renderer keeps a small local record of interpolated draws. No manual mark or screen recording is required. You can turn off recording and keep the motion correction. The unattended benchmark uses separate timing files and skips motion capture.

To make a copy before the next Play, exit to **Last performance → Export trace → Save ZIP**. Choose **Without images** if offered. The export includes device model, Android API, settings, frame timings and numerical motion data. It stays on the device until you choose to share it. The numeric samples include game-derived coordinates and transforms. Treat the ZIP as private. Timing capture and motion capture are optional. On a file error the game can keep running without them.

## What changed

A bad joint assignment can pass the 0.37 history checks when a palette slot moves, when vertex positions vary, or when separate passes each support a different part of a pose. In the original 3× test a 68-pixel marker grew by 134 to 184 extra rows for one picture. 68 is the expected height of that test marker. It has no connection to a threshold in the renderer.

0.38 checks the candidate 50% pose after the existing corrections and before uploading positions. It examines eligible colour-writing perspective draws that use several matrix rows or belong to an indexed model. It tests the largest depth-normalised point displacement and a connected edge crossing a joint boundary. It never joins separate strips. For suspected excursions it searches the previous game frame by actor, view, primitive, pass and geometry. Palette slots may change. Small position changes or a small common origin shift are allowed. Conflicting previous samples leave the draw without a trusted history.

The check compares both endpoints in a shared view and compensates for the motion of the model origin when possible. The score estimates a 3D distance in pixel units at the subject's depth. It does not count incorrect pixels. The threshold allows normal turns and increases with endpoint travel or edge length. With no usable earlier geometry the check requires severe edge stretching. With no camera reference only a suspect cross-joint sample can trigger a correction.

For a rejected draw the current pose follows the halfway camera and available model translation. Its local articulation can lead the rest of the body by half a tick in that picture. The original palette is restored after the draw. Real game pictures, the 0.23 motion option, 30 FPS and the game simulation stay outside this correction.

## Local replay

From the repository root with Python 3 and a C++20 compiler on little-endian Linux, use a fresh output directory for each session.

```sh
python3 android/tools/gameplay_trace.py --input TLS-Trace-0.38.zip --out example
c++ -std=c++20 -O2 -ffp-contract=off -Iandroid/native android/tools/replay_motion.cpp -o replay-motion
./replay-motion example/motion.bin
./replay-motion example/motion.bin --threshold 1.5
```

The analyzer writes motion.csv with draw, frame, model, flags, score and limit. Picture IDs link each sample to the timing records when the pair is still present and unique. A missing picture ID can mean that a picture was skipped or that timing history has rolled over. The C++ tool checks original scores and actions, verifies the selected final transforms, evaluates the resulting pose and ranks unusual samples. A threshold multiplier tests sensitivity on the same stored inputs. It does not change the APK.

This is a replay of the final numerical decision for a selected vertex or edge. It cannot regenerate a whole frame, run the earlier tag matcher, or prove a draw reached the display. Occlusion, texture faults, single-matrix draws with no actor, skipped or ghost geometry, CPU-interpolated vertices, camera-plane crossings and defects present in the original frames can escape detection. An absence of flags does not prove a clean picture. Use frame timings to investigate display stalls separately.

## File layout

The local file occupies 131,136 bytes. A 64-byte header uses magic TLSMOT38, format 1 and the same session identifier as frames.bin. There are up to 256 records of 512 bytes. The recorder reserves room for 48 recent flagged draws, 128 earlier high-scoring flags, 48 high-scoring unflagged draws and 32 sampled controls. Slots can be out of order. The writer publishes the frame number last and an interrupted slot with frame zero is ignored. Counters cover the session. Retained draws are deliberately biased toward anomalies.

The layouts are in android/native/motion_log.h. Each record has a 64-byte prefix and 112 floats. The following offsets are float indices in the payload. Matrices have three rows of four floats.

| Offsets | Contents |
| --- | --- |
| 0–47 | Previous in common view, carried current, proposed and selected transforms for point A |
| 48–53 | Previous and current local coordinates of A |
| 54–65 | Previous, carried, proposed and selected positions for the companion B |
| 66–76 | Four lens values, viewport and half-step displacement |
| 80–103 | Current and previous original transforms for A |
| 104–111 | Scissor, previous row, primitive, draw kind and interpolation fraction |

Use the Previous and Seam flags in android/native/motion_guard.h to tell whether the prior endpoint and companion are available. No GPU readback is introduced for these measurements.

## Regression suite

After building the host runtime as described in the [preview guide](README.md), run

```sh
TLS_TEST_SPATIAL_ONLY=1 TLS_TEST_SPATIAL_SWEEP=1 bash android/tests/interpolation.sh
TLS_TEST_MASKS_ONLY=1 TLS_MASK_LONG=1 bash android/tests/interpolation.sh
bash android/tests/motion_log.sh
bash android/tests/motion_replay.sh
bash android/tests/gameplay_trace.sh
```

The 3× GLES sweep varies the primitive, slot, amount of stretching and direction of camera and actor motion across 96 synthetic sequences. It checks vertical bounds and horizontal centres for three original and two intermediate pictures per sequence, including recovery. It runs with capture both off and on. A separate reference rasterizer compares moving silhouettes at five scales, with an edge tolerance for sampling conventions. These are host regression tests. They do not establish the frame cost or visual outcome on a particular phone.

## Host results for this preview

| Check | Result |
| --- | --- |
| 0.37 renderer with the new sweep | 64 unexpected stretches in 480 pictures, all on interpolated frames |
| 0.38 renderer, same sweep | 480 of 480 correct with logging on and again with logging off |
| Retained decisions from the sweep | 144 replayed, 64 flagged and corrected, zero replay mismatches |
| Threshold raised by 50% offline | 10 fewer flags, missing 10 of the known injected failures |
| Reference silhouette comparisons | 2,730 original and 2,700 intermediate pictures, zero errors outside the edge band |
| Dedicated presenter, ZIP with and without images | All five presented intermediate pictures linked to their original frames, zero numerical replay mismatches |
| 0.23 compatibility | 52,031 lines of matrix and acceptance results matched in classic mode |

The sweep is biased towards failures by design. These counts cannot estimate how often a real game will trigger a correction. The capture intentionally has no copy of the game or a rendered scene.

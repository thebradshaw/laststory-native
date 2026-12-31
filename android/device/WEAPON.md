# Record once and replay weapon motion

Android 0.41 can replay 0.40 recordings. During normal Play with Improved motion enabled it checks whether all rigid position loads for one model in one camera agree on a transform in each of two consecutive updates. The transform can inherit slight scale differences from a character. The renderer uses its inverse to check that the model root stays at the same point in local coordinates as the part rotates. This lets the hand and waist equipment use their own motion even when another pass reuses their draw names.

An accessory must first move to qualify. It can keep that match while stationary. Conflicting poses, an inconsistent pivot, changed handedness or missing history rule out this match. Teleport and camera-cut checks still apply. Recording is optional.

## On the phone

1. Select **Performance → Record… → Weapon motion → Play and record**. This launch uses the saved resolution and temporarily enables Smooth 60, Improved motion, the dedicated presenter and recording.
2. With the sword and hilt in clear view, walk for at least four seconds. Tap **Mark** once while walking. Keep moving for a further second, then exit. The first tap freezes the recent window after a short tail.
3. Before the next launch, choose **Last performance → Export trace → With thumbnails**. Keep the ZIP private. The images can contain names and dialogue. The numeric file includes game-derived joint transforms, camera movement and sampled coordinates. Nothing is sent automatically.

There is no need to touch the blade on the phone or run a separate screen recorder. Recording costs about 108 MiB plus the ZIP and can affect timing. For pacing benchmarks use ordinary Play. The app replaces the previous capture on the next launch.

## What can be verified

Names at the graphics interface identify transforms, not equipment roles. The analyst selects a visible blade point and a grip point in one original picture. They may lie on the same part. The tool ranks nearby parts and preserves the local 3D fraction along a segment between two sampled extrema. Selection requires visual confirmation over several poses. A nearby point may be on the hand, on another weapon or behind the character.

The recorder keeps up to 120 game updates, 200 thumbnails and the ordinary timing trace. The timing IDs link the samples to the thumbnails. It records the ordered camera and tagged perspective position loads, owner roots, geometry signatures, viewport, projection and six local extrema per retained part. It stores the real matrix, the pose before draw corrections and the final midpoint matrix. Matrix rows, draw numbers and material IDs can change. Matching uses owner, view, geometry and tag, with a limited allowance for an unambiguous rigid tag change. Unresolved matches leave holes in the track. Missing pictures, material changes, mesh deformation and occlusion can all reduce coverage.

Every 512 KiB slot reports omitted parts and incomplete load histories. A history truncated by the command limit is discarded for pose replay. Existing 0.38 and 0.39 traces lack this continuous history. The ZIP contains no full geometry buffers or game executable. The small 0.38 motion samples remain useful for checking individual guard decisions.

## Offline workflow

Stage the [host runtime](README.md#verification) from the version that made the recording. Run these commands from the repository root.

```sh
bash android/tests/weapon_replay.sh /tmp/pose-base --self-test
python3 android/tools/weapon_walk.py --input walk.zip --out review
```

Open review/walk.html locally. Pause at an original image with a clear silhouette. Click the blade tip and the centre of the hilt. Append the displayed arguments to the next command. These example coordinates belong to the synthetic regression test.

```sh
python3 android/tools/weapon_walk.py --input walk.zip --out review \
    --baseline /tmp/pose-base --frame 4 --blade 149 78.75 --hilt 149 101.25
```

Check the two marker tracks in the updated page using the arrow keys. The tool reports competing matches. Use `--ranks 2 1` to try the second blade candidate and the first grip candidate. Choose another reference if the tracks stray. Retain the confirmed landmarks.json with the original capture and preserve the baseline executable. The pins are bound to the exact weapon.bin contents. No repeat selection is needed when changing the renderer.

After building another version of the host runtime, compile its replay tool under a different name. Compare both versions using the same inputs.

```sh
bash android/tests/weapon_replay.sh /tmp/pose-next
python3 android/tools/weapon_walk.py --input walk.zip --out candidate \
    --landmarks review/landmarks.json --baseline /tmp/pose-base --candidate /tmp/pose-next
```

The CPU tool feeds typed camera and position records to the actual renderer pose matcher. No code from the trace runs. The report checks the baseline against the captured pre-draw pose at each visible landmark. A matrix element error above 0.0001 suppresses the candidate point. The comparison uses the observed lens and viewport. It can test changes to pose matching. It cannot reproduce arbitrary changes to geometry-dependent draw corrections, occlusion, shading or display timing. The captured final position and the pre-draw cross distinguish changes applied later in the pipeline.

In tracks.csv coordinates and distances use the 320 × 180 preview grid. Each interpolated point precedes the real picture with the same update number. Excursion is the distance outside the straight segment between the surrounding real positions. Curved motion can have a real excursion. For automated checks, `--max-extra 0.1` fails on an increase above 0.1 preview pixels versus the baseline, a missing candidate or an unverified baseline on a comparable interval. Review coverage and the actual path as well. This measures one type of overshoot, not all visible vibration.

## Replaying missing history

The first position in a recording has no earlier movement history. The capture also excludes orthographic passes. Build the 0.41 replay tool against each staged renderer using `TLS_TEST_RUNTIME` to select its runtime directory. To test the influence of missing inputs, add `--idle-start` for two prior stationary updates and `--duplicate-pass 0x51` for a simulated extra pass. Replace the synthetic example ID with the hexadecimal owner printed during selection, prefixed by `0x`. Repeat the latter flag for multiple models. The options apply equally to the baseline and candidate. They leave all recorded transforms intact.

First check the baseline against the captured matrices. Repeat the candidate comparison with and without the simulated inputs. Matching the original under a simulation establishes a reproduction, but cannot prove which omitted passes actually ran. The tool only scores candidate points where the baseline agrees with the recording.

The reversal columns in tracks.csv mark a turn over 90 degrees between the two projected half-steps. Missing pairs stay blank. Inspect these alongside excursion and coverage. A projected point may lie off screen or behind another object. These counts measure movement and do not count dropped frames.

## Tests

Run `bash android/tests/weapon_walk.sh` after staging the host runtime. The test renders two synthetic parts moving against a camera pan, packages the recording with the launcher ZIP writer, replays the position loads and checks both tracks against the captured pixels. It also tests timing-only export, pinned points, tag changes, gaps, malformed input, cuts and ring wrap. Setting TLS_WALK_TEST_ROOT to a fresh absolute directory preserves the test outputs.

Run `TLS_TEST_SPATIAL_ONLY=1 TLS_TEST_WEAPON_STRIDES=8 bash android/tests/interpolation.sh` to check repeated idle, walk, reverse and pause sequences at 3× with recording off. The second half adds orthographic loads, changing names and alternating draw order without clearing history. The test reads the rendered positions of four independent markers and checks each against an analytic target within one internal pixel. The full interpolation suite also tests conflicting loads, scenery, lights, camera changes, turns, vaults and teleports.

To test dependence on history, run `python3 android/tests/weapon_history.py review/weapon.bin /tmp/pose-next review/landmarks.json`. You can append further landmark files from the same recording. The test compares the candidate's continuous results for the pinned models with separate replays starting at each comparable pair. It tries a clean start, idle history, a duplicate pass and both. It flags changes in exact matrix output. Use this on a continuous walk with independent rigid accessories. A genuine visibility change or a deliberate history-dependent rule may also affect the result. Check the path and the baseline separately.

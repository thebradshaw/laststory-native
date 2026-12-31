# Smooth 60 shadow test 0.49.1

> Historical test notes. For the released fix and current instructions, see [0.49.3 player shadows](SHADOW493.md).

This private test includes 0.48 and 0.49. Both new corrections require Improved motion interpolation, Interpolate character shadows and Interpolation refinements. It leaves the 30 Hz game update, real pictures, resolution and HQ shadow setting alone.

## On the Odin 3

Use normal Play with the same save and run straight across the stone bridge. Keep 3×, Smooth 60 and HQ shadows off on the first run. Watch the silhouette beside the player's right foot, then the head and the blade shadow. Stop and turn the camera. Check for any separation when other party members enter or leave the frame.

Exit to the launcher. Open Settings → Advanced → Last performance → Copy report before the next launch. Keep the Graphics, Shadows, Shadow detail and Refinements lines with a short clip from the same run. If the problem remains, a second run changing only HQ shadows to on can isolate the game's simplified shadow path. The built-in benchmark sets its own options.

The Windows signing kit targets the regular app ID and requires the existing release key. The signed test APK installs separately and requires a separate game import. Keep your current installation and saves.

## Evidence from the 0.49 recording

The upper shadow on the stone bridge reverses vertical direction on successive frames. Block matching on 640 × 360 samples from 1.45–1.99 s gave alternating median displacements of roughly −9.5 and +9.9 pixels at the source resolution. From 2.60–3.11 s the equivalent pair was +9.7 and −10.2 pixels. The belt and a patch of stone moved consistently between the two sets of frames. These estimates refer to that region of the shadow, not the entire image.

The Odin 3 report showed 28,063 tagged offscreen draws and 19,516 pairs. All 14,213 blended draws counted as rigid attachments. The 0.49 skin shadows counter measures only corrections for remapped joint history. It cannot by itself measure body coverage. The totals describe the whole session and cannot identify one character or one draw.

## Changes in this test

A simplified shadow can have no equivalent visible mesh, missing joints, or a palette that disagrees with the visible one. If the original match fails, the renderer now compares the shadow mesh to its own previous real draw. The owner, joint tags, draw type, local positions and vertex matrix selections must match. Two independent rigid models in the same pass must agree on the world-to-light transforms at both ends. Each shadow joint is then brought into world space, interpolated and projected through the current light. Its movement comes from the joint's own history.

A separate texture matrix on a receiving surface could also move the shadow lookup by half the camera step. The renderer keeps the real light lookup for a dedicated texture row on a verified shadow copy. It checks for sharing with vertex positions, other texture coordinates and other materials before changing draw-local scratch data.

The extra history is capped at 256 candidate draws. Fresh geometry comparisons for this fallback are limited to 4 MiB per game update. No extra render pass or pixel readback is used in gameplay.

## Read the Shadow detail line

| Counter | Meaning |
| --- | --- |
| indexed | Directly matched indexed caster draws blended |
| proxies | Shadow draws recovered from their own history |
| missing poses | No matching camera model |
| missing joints | Missing joint match or ineligible rigid pose |
| rejected lights | Direct light check failed |
| missing anchors | Insufficient agreeing references across the two passes |
| missing history | No unique matching previous draw within the comparison budget |
| receivers | Dedicated shadow texture matrix corrections |

These are cumulative draw or matrix counts. A failed direct match can also count as a successful proxy. Normal blended draws equal indexed plus proxies plus the attachments on the Refinements line. A nonzero count alone cannot establish that the player's shadow is correct.

## Validation

Host tests at 3× verify exact shadow-map and ground pixel positions, independent joint speeds, moving camera and light, conflicting references, missing joints, different palettes, changed owners, teleports, dedicated and shared texture rows, HUD isolation and disabled controls. These tests use synthetic commands. The bridge still needs to be checked on an Android device.

To reproduce from the v0.47 source tree, apply the cumulative patch once. With the dependencies in the device guide installed, run the following commands.

```sh
git apply Shadow-0.49.1.patch
python3 android/build.py --portable --host-test
bash android/tests/source.sh
bash android/tests/restart.sh
TLS_TEST_MOTION_COMPARE=1 bash android/tests/interpolation.sh
python3 android/device/build_device.py --motion-test
```

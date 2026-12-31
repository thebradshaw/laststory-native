# Smooth 60 pose checks for Android 0.33

The earlier [0.32 comparison with the PC renderer](MOTION-032.md) covers fast movement, the camera and rigid joints. This update addresses the case where one part of a character jumps ahead of its neighbours for one picture.

## What changed

When the game supplies a verified model, the renderer groups its bone matrices by instance, palette, skeleton and camera. It uses the movement of the whole model to decide whether to blend the pose or take the new pose immediately. The jump threshold stays at the larger of 0.6 world units and 35% of the nearer root depth. An individual bone can no longer trip that threshold just by rotating about a distant point.

The same palette entry can be loaded into different slots or reused by many materials. These loads share a previous transform whenever their values agree. A missing or conflicting entry follows the body's translation with its current local shape. The history expires on a missed real frame. A shadow pass cannot supply an earlier pose for a newly visible perspective view.

The midpoint calculation applies the same rotation correction to all four matrix columns after removing root travel. This keeps a fixed attachment point in place when skin weights shear or scale a joint. A singular basis with usable endpoints can still follow the straight line between those endpoints. Very large turns can shorten the apparent limb for a frame. Unverified models still use the ordinary matcher. The change leaves the simulation and the original pictures at 30 Hz.

## What the measurements mean

On Mesa GLES, the test reads every original and intermediate image from the 1920 × 1344 target. It compares three marker centres with the positions prescribed by the fixture. A marker error of 0.75 internal pixels or more, or a vertical split over one pixel, fails the test. The two builds used the same geometry, projection, animated joint offsets and camera. The baseline was run with the failure assertion inverted for measurement.

| Test | 0.32 peak error in pixels | 0.33 peak error in pixels |
| --- | ---: | ---: |
| Fast turn at takeoff | 47.036 | 0.393 |
| Landing at close range | 74.001 | 0.399 |
| Weighted skin | 20.963 | 0.392 |
| True teleport | 0.481 | 0.481 |
| Repeated material passes | 47.036 | 0.392 |
| Newly visible joint | 47.036 | 0.393 |
| Collapsed local axis | 47.036 | 0.393 |
| First recording, first lift | 3.440 | 0.421 |
| First recording, second lift | 3.422 | 0.408 |
| Second recording, first lift | 3.422 | 0.463 |
| Second recording, second lift | 3.422 | 0.396 |

The last four fixtures use blade heights measured at x = 1380 in two 2340 × 1080 gameplay recordings to drive vertical motion on a synthetic rig. They do not recover the original mesh, joint rotations, game state or camera. The other tests isolate plausible failure mechanisms. The numbers measure the test rig, and a phone run is needed to assess the actual face, hand, sword and timing.

The 4,096 transform cases also ran through the NDK-built midpoint function under ARM64 user-mode emulation. Maximum world-space pivot error was 0.00000763. Other cases check multiple actors, view isolation, history expiry, changing pass counts, mirrored turns, cuts, shader caching and presentation under simulated GPU pressure.

## Reproduce on Linux

With the host dependencies available, run the following commands from the project root.

```sh
python3 android/build.py --portable --host-test
bash android/tests/render_options.sh
bash android/tests/pose_stream.sh
TLS_TEST_MOTION_COMPARE=1 bash android/tests/interpolation.sh
```

The first motion pass intentionally reproduces earlier failures with the 0.30 policy. The improved pass runs the 0.33 tests. The [pose fixtures](../tests/pose_cases.inc) contain the measured motion inputs. For a shorter run use `TLS_TEST_ATTACHMENT_ONLY=1 bash android/tests/interpolation.sh`.

## Phone check

Use **Play** at **3× Smooth 60** with **Performance → Improved motion interpolation** on. Watch the facial profile at takeoff, the grip as the blade rises and the forearm on landing. **Last performance → Poses** shows cumulative counts by model and camera. Jumps are whole-pose decisions. The remaining counts describe matrix loads, including repeated materials. Linear fallbacks are included in the blended total. Root-only entries lacked a reliable local pair. A zero pose count during gameplay would mean the new path was not reached.

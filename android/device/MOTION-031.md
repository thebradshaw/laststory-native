# Smooth 60 interpolation audit · Android 0.31

**The renderer can deliver a frame on time and still put a joint in the wrong place.** During a walk, a hand can move smoothly while the elbow shifts sideways on every second picture. A highlight can jump ahead even when the joint itself is correct. Both effects showed up in controlled tests of the 0.30 renderer.

Smooth 60 keeps the game at 30 updates per second. Between two game poses the renderer reconstructs another picture, including the view, projection, model transforms and lighting. The 0.31 changes affect that reconstruction. The shader compilation policy, display scheduler, resolution, game timing and on-device compiler remain unchanged.

## Results at 3× Smooth 60

The tests feed synthetic motion through the Android renderer on Linux with Mesa GLES and read back the 1920 × 1344 internal targets. The same test binary ran with both motion settings. The first five rows include only synthetic fixtures that exposed an error. The final row tracks the earlier cases as controls.

| Check | 0.30 motion | 0.31 motion |
| --- | ---: | ---: |
| Mirrored limb centres outside 0.6 px | 40 of 98 | 0 of 98 |
| Walking frames with a misplaced or distorted part | 45 of 171 | 0 of 171 |
| Bone lighting samples off by more than one channel level | 9 of 33 | 0 of 33 |
| Intermediate camera views with a change in target size | 6 of 8 | 0 of 8 |
| Intermediate zooms off by more than one pixel | 4 of 4 | 0 of 4 |
| Original grip and blade checks outside tolerance | 0 of 285 | 0 of 285 |

These are accuracy checks for constructed scenes. The counts describe different measurements and should not be added or read as gameplay failure rates. All pixel distances are in the internal target before scaling to a phone screen.

## What changed

### 1. A rotating limb could slide off its joint

A matrix stores rotation and translation separately. If a limb rotates about a point away from the model origin, that translation follows a curve. Taking the straight midpoint of the translations while turning the limb halfway can pull the joint sideways. This is especially visible when alternating reconstructed and original poses.

For matching, rigid bone matrices, 0.31 uses the same relative rotation to calculate the half-step in position. It allows mirroring, tapers the correction between 30° and 60° per game update, and leaves independent props and texture transforms alone. The two shape-palette paths now carry distinct information identifying the shape and the type of matrix load.

The worst centre error on two mirrored limbs with a moving camera fell from **12.159 to 0.433 pixels**. The test reads both centres on 25 source frames and 24 intermediate frames. Another 256 tests rotate about arbitrary 3D axes, including mirrored bases and motion along the axis. The maximum matrix element error was below 0.000001.

### 2. Moving parts could borrow a neighbour’s previous pose

One drawing identifier can cover several objects. A material pass can repeat just one of them, or the renderer can submit them in a different order. Pairing by occurrence can then move a piece toward the wrong object for one frame.

For groups of two to four loads, the new matcher groups exact repeats and checks each distinct pose in world space. It accepts only an unambiguous one-to-one mapping under small position and orientation changes. It reuses that result for the current view. Existing handling remains in place for changing object counts, ambiguous motion, larger groups and known queues of effects.

The old setting failed 12 of 57 frames with an extra material pass, 8 of 57 with reordered draws and 25 of 57 when two differently oriented parts shared a pivot. With the new setting, all three passed. The test limits horizontal centre error to one pixel and area change to 3%. The largest new errors were 0.049 pixels and 0.15%.

### 3. Light could move one picture ahead of the body

One draw may contain several bones. Its vertices were in the halfway pose while its lighting directions still described the next full pose. This made the surface shimmer. The new path reconstructs each matching normal matrix from the halfway pose when the source is a verified copy of the position basis or its inverse transpose. It leaves independently authored lighting directions intact.

A three-bone test with six game poses and five intermediate poses reduced the worst brightness error from **94 levels out of 255 to zero**. The independent normal remained stable.

### 4. Camera distance and zoom could pulse

During a constant-radius orbit, a straight line between camera positions cuts inside the arc. A stationary target grew two pixels taller on six intermediate frames and two pixels wider on four. The new camera path estimates the orbit radius from how the eye and view direction change together. It reduces the correction as the motion departs from an orbit. Straight pans, rotations in place, reverse parallax, scale changes, large jumps and unrelated motion have separate controls.

All 17 pictures in the orbit test now match the expected image pixel for pixel. A separate zoom test varies the number of repeated lens loads. When each side contains identical copies of its own projection, the renderer can still calculate the halfway lens. Conflicting projections remain excluded.

## Where uncertainty remains

No new movement capture identified the exact draw that looked odd on the phone. These tests establish several ways the renderer could produce the symptom. They cannot establish which ones occurred in that scene, how often they occur, or the performance cost on Adreno.

Two source poses do not uniquely determine a joint’s path when the pivot itself moves or the animation changes abruptly. A camera tracking a moving subject can resemble an orbit. Fades, newly visible geometry, particles, animation holds and genuine camera cuts can still produce uneven motion. The renderer keeps its existing fallbacks in those cases. Timing tests from three older benchmark routes and 270 timing variations check the scheduler only. They contain no per-bone motion.

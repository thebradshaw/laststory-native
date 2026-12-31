# Android 0.37 replay tests

## Why 68 pixels is correct

The marker in the joint test covers 5% of the 1,344 internal rows at 3×. Its mathematical edges are at 638.4 and 705.6. With one sample per pixel, the centres from 638.5 through 705.5 are inside the marker. That gives exactly 68 lit rows. An intermediate image covering 404 rows has 336 rows of excess height. The test now requires the precise first and last rows and checks the horizontal centre separately.

In a repeated lighting pass, the moving marker covers 96 × 68 pixels in both original frames. The left, middle and right centres along the horizontal axis are 960, 974 and 989. On 0.36 the interpolated image reaches row 1041. On 0.37 all three images span rows 638 through 705. The check uses the rendered colour buffer before final display scaling.

## Changes since 0.36

With improved motion enabled, 0.37 matches multi-joint geometry by model, view, primitive, occupied matrix rows, vertex positions, piece boundaries and per-vertex position indices. Different material colours, normals, UVs and texture IDs can share a pose. A candidate hash narrows the search. The renderer checks the complete geometry before correcting a joint. Ordinary animation takes a short path when the matrices agree.

If the current history for a joint matches any verified previous pass, the renderer leaves it alone. If all matching passes agree on another history it uses that transform. If they disagree and none support the current history, it uses the joint's current local pose with just the model translation and camera interpolated. Each repair is scoped to the draw. This fallback can trade a step in local animation for a stable shape. More than 64 candidates, incompatible geometry, cuts and missing pose history skip this extra correction.

A separate check rejects order and proximity matches between incompatible projections, named and unnamed draws, and colour or alpha write masks. This prevents a hidden pass from taking over a visible draw when their order changes.

## Regression results

In 16 short 3× skinning scenes, each with three original frames and two interpolated frames, 0.36 failed 12 of 32 interpolated frames. On 0.37 all 32 interpolated and 48 original frames met the row and centre checks. The separate inherited-row case also passed. Tests include repeated passes, changed pass counts, differing interior vertices, changes to colour, UVs, normals and texture IDs, 33 repeated passes and contradictory joint histories.

The longer Mesa GLES test places 20 moving shapes at different depths in a grid. It reverses draw order, pans the camera and assigns two to four joints per shape. The reference computes each expected silhouette from the motion equations without invoking the renderer's interpolation code. It checks original and intermediate images, including empty space. A 0.1-pixel band along the mathematical edges is excluded for rasteriser rounding. Each shape's expected extent must fit in its own cell.

| 3× scene | 0.36 incorrect intermediate frames | 0.37 incorrect intermediate frames |
| --- | ---: | ---: |
| Ordinary motion | 0/90 | 0/90 |
| Reassigned joint | 0/90 | 0/90 |
| Reassigned joint with repeated pass | 90/90 | 0/90 |
| Reassigned joint with changing colour | 90/90 | 0/90 |
| Reassigned joint with animated UV | 90/90 | 0/90 |
| All three changes and a moving upper edge | 90/90 | 0/90 |

The five scales were 1×, 1.5×, 2×, 2.5× and 3×. Across all five, 1,800 of 2,700 intermediate images in 0.36 and zero in 0.37 had a discrepancy. All 2,730 original images passed in each version. These scenes force address reuse on roughly half the shapes in each step. These counts measure stress-test coverage. The frequency of glitches during gameplay is unknown.

Run the full sweep from a prepared Linux host tree with Mesa. The short test below the 0.36 notes also runs all six scenarios at 3×.

```sh
TLS_TEST_MASKS_ONLY=1 TLS_MASK_LONG=1 bash android/tests/interpolation.sh
```

The recording from 0.35 shows the symptom. Without the original sequence of draw commands and joint transforms, it cannot identify which path caused that frame. These tests verify the synthetic reproductions. Hardware gameplay and frame pacing still need device verification.

## Earlier 0.36 replay tests

A recording of 0.35 shows a narrow vertical stretch above the player’s head for a single picture. The blade and guard remain visible. A recording does not contain draw identifiers or joint matrices. These tests exercise distinct ways a similar stretch can happen in the renderer.

### Synthetic scenes

Mesa GLES rendered the shapes at 1920 × 1344 using three game frames at a time for the joint tests. The expected height before rasterisation was 67.2 pixels. The original tests checked position and height to within one pixel. The current tests also require the exact covered rows.

| Fixture | 0.35 midpoint height | 0.36 midpoint height |
| --- | ---: | ---: |
| Reassigned joint, stationary mesh | 404 px | 68 px |
| Reassigned joint, moving body and camera | 404 px | 68 px |
| Inherited transform overwritten later in the same frame | 404 px | 68 px |
| Named draw followed by an unnamed draw with the same key | 138 px | 68 px |

The 0.35 column uses the old renderer and the same new tests. These measurements describe the synthetic mesh. No gameplay recording was used as a substitute for the original drawing commands.

### Corrections in 0.36

- The real frame can skip a matrix load when its value is unchanged. The replay must begin with the same raw matrices and row metadata that the original frame inherited. This includes pending tags and the model identity. Nested passes also restore this state.
- An address reused in one model can give an unrelated joint a previous transform. With **Improved motion interpolation** enabled, a draw with multiple indexed transforms can use its own previously drawn transforms. The correction requires a consistent model and view, identical geometry and slots, an unambiguous previous draw and a disagreement with the current pairing. The corrected transforms apply only during this draw. The raw log counts these changes on the `skin` line when they occur.
- Ordered matching includes every draw in both frames. Counting only the unnamed draws during replay can make the matcher select the first of two similar draws, even when only the second was visible.
- The projected texture test checks the matrix uploaded for two groups of vertices. Every group has its own four-byte count. Skipping only the first count can make an unused colour channel in the next group affect a shadow or light. The test varies that channel while checking for the same 0.25 offset. A texture-coordinate change alone cannot establish the cause of a silhouette change.

## Running the short checks

After the Linux host build, run the following from the repository root.

```sh
TLS_TEST_MOTION_COMPARE=1 TLS_TEST_ATTACHMENT_ONLY=1 bash android/tests/interpolation.sh
bash android/tests/trace_scenes.sh
```

The first command includes the two joint cases, inherited state, draw ordering, projected textures, blade and grip motion, vaults, camera movement and the earlier torch controls. The second checks the optional recorder with Mesa. Record glitch now uses 320 × 180 images. Sparse capture retains its prior dimensions. Both formats are accepted by the Android exporter and desktop tools.

Turning off improved motion still selects the 0.23 position matcher. The 52,031-transform comparison in [the placement tests](PLACEMENT.md) covers that matcher. The shared state and draw-order repairs also apply when that switch is off.

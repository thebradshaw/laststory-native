# Attachment motion in 0.39

Use **Improved motion interpolation** with **Smooth 60**. The 30 Hz game still supplies both endpoints. These changes affect the intermediate picture. The classic motion option bypasses the new logic.

## Matching a joint across materials

In 0.38 the renderer could detect a stretched edge on a skin and correct that draw. A smaller part using the same joint could lack the edge that triggered the correction. The two parts would then separate for one picture, even when presentation was evenly spaced.

The renderer now shares a rejection across matching draws in the same frame, actor and view. Both the proposed and carried transforms must match exactly. The companion must have a named indexed joint, a verified root and camera, and no reliable earlier geometry. Only the matching joint is replaced on that companion. The palette is restored after the draw.

If the smaller part draws first, a large unexplained movement triggers a forward check for a later torn edge. This uses the current actor's recorded transforms and geometry with a budget of 32,768 vertices per request. Ambiguous matches, smaller movements and cases outside the budget may still escape correction.

## Rigid parts

When a moving model has no indexed skin of its own, an attachment can change its shape tag between updates. The renderer can now pair a replacement name when every rigid position load agrees within each update, the same model and camera are paired, and motion of the rigid origin matches the model. The transform must also pass the existing rotation and scale checks. The rule excludes stationary roots, normal matrices and conflicting poses.

## Replaying a trace

Follow the [trace export instructions](GUARD.md). To compare the saved decisions in a 0.38 capture, run these commands at the repository root.

```sh
python3 android/tools/gameplay_trace.py --input TLS-Trace-0.38.zip --out example
c++ -std=c++20 -O2 -ffp-contract=off -Iandroid/native android/tools/replay_motion.cpp -o replay-motion
./replay-motion example/motion.bin --compare-shared
```

The comparison groups the retained samples independently of storage order. It cannot reconstruct missing meshes, the forward search or the rigid motion history. Measurements precede rasterisation. A trace alone cannot identify a weapon or say whether a draw was visible.

For 0.39 use the same tools without `--compare-shared`. The binary layout stays compatible with 0.38. In `motion.csv`, flag 2048 indicates a shared correction and 4096 indicates a rigid draw. The session repair total includes companion corrections, so it can exceed the number of directly flagged draws. The breakdown by flag covers only the retained subset.

## Regression tests

After staging the [host build](README.md#verification), run

```sh
TLS_TEST_SPATIAL_ONLY=1 TLS_TEST_SPATIAL_SWEEP=1 bash android/tests/interpolation.sh
bash android/tests/motion_replay.sh
```

The 3× Mesa tests measure pixels on synthetic geometry with capture on and off.

| Case | 0.38 | 0.39 |
| --- | --- | --- |
| Detached detail in two draw orders and two matrix slots | 168 pixels out of place in four midpoints | All four within tolerance |
| Two moving markers with a changing shape tag | Six of six midpoints overshot by 12 pixels | All six correct |
| Same markers with a stable tag | Five correct | Five correct |

In the moving test the camera contributes −6 pixels and the model advances 24 per game update. The expected step is +9 per displayed picture. Check both the intermediate position and the following step. Checking only the original game frames would miss the +21, −3 sequence.

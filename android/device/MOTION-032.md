# Smooth 60 interpolation audit

This audit compares internal renderer builds. For installation and updates, see the [Android guide](README.md#installation).

The desktop renderer and Android 0.31 can both mistake sustained motion for a series of teleports. Android 0.31 also added a separate source of sideways movement when the body travels across a rotating joint’s axis. The two faults can make a weapon appear to vibrate even when the display meets every deadline.

## Desktop comparison

The baseline is [the original PC renderer at 6d0d6e5](https://github.com/thebradshaw/laststory-native/blob/6d0d6e52b1106e3023b72117ee125711361c5a50/patches/wiikit-local.patch#L5949-L5956). Its patch applies to WiiKit revision `241ab87091571df299196d1064eb2791d111eeed`. The desktop tests ran the patched renderer on Mesa OpenGL 4.5. The Android tests ran the staged Android renderer on Mesa GLES. Both used synthetic geometry. The check reads the 1920 × 1344 internal image before display scaling.

Each row measures 24 interpolated pictures with two parts per picture. A failure means the rendered centre missed its expected position by more than 0.6 internal pixels. All 50 original-pose checks per test passed. The last two rows give 0.32 the model position that the new hooks are designed to supply.

| Motion | Original PC | Android 0.31 | Android 0.32 |
| --- | ---: | ---: | ---: |
| Fast vertical motion from the first step | 48/48 | 48/48 | 0/48 |
| Fast motion after only one side had a shorter first step | 24/48 | 24/48 | 0/48 |
| Both sides had a shorter first step | 0/48 | 0/48 | 0/48 |
| Fast motion with repeated matrix loads | 48/48 | 48/48 | 0/48 |
| First rotation after four pauses | 4/48 | 4/48 | 0/48 |
| Offset joint, body moves along the axis | 36/48 | 0/48 | 0/48 |
| Offset joint, body moves across the axis | 36/48 | 34/48 | 0/48 |
| Centred joint, body moves across the axis | 16/48 | 34/48 | 0/48 |

The worst fast-motion error fell from 47.381 to 0.547 pixels. The first turn after a hold fell from 52.119 to 0.408 pixels. The centred joint is a genuine regression in 0.31. The Android 0.30 control passed that case, and desktop only missed on the mirrored side. The [earlier audit](MOTION-031.md) describes where the 0.31 pivot correction helped.

## Sustained motion

The desktop and 0.31 jump check sets the previous distance to 0.01 after rejecting a step. The next threshold is then 3 + 4 × 0.01, or 3.04 units. A steady 3.5-unit movement can get rejected indefinitely, while an otherwise identical part that starts with a shorter step keeps blending. In each rejection the interpolated picture can already contain the next full pose.

For a stable match, 0.32 checks travel against the nearer endpoint’s depth. It recognises identical copies even when both pictures have the same number of loads. With no verified model, a bounded rigid step can pass immediately. Larger steps up to 38% of depth require two consecutive, similar displacements in the same direction. The recovery test deliberately skips one uncertain step. Reversals lack that evidence, and cuts reset it. A separate check permits a small pivot displacement on the first rotation after a hold.

## Rotation and body movement

The 0.31 pivot correction could interpret the body’s translation as part of a turn. The new game hooks match an instance to its matrix palette during culling and drawing. The renderer uses its world position to estimate the movement shared by the whole figure. It applies the rotational correction to the remaining displacement and retains the shared movement in the translation blend. The correction reaches full strength through 45 degrees and fades out by 75 degrees.

The model identity must agree across the paired loads. The game-side lookup checks guest addresses, frame, palette owner, skeleton and finite coordinates. Conflicting or expired entries fall back to the ordinary matching path. The renderer keeps the teleport check for a model whose position jumps. The new metadata travels through the FIFO with the matrix name. The game simulation, timing, shader preparation and display scheduler are unchanged.

## Limits and verification

The host tests measure positions, shape, colour and continuity on controlled scenes. They cannot establish how often the phone supplies valid model positions, or prove that these faults explain every frame in a gameplay recording. Newly visible geometry, an ambiguous owner, abrupt animation changes and genuinely missing display frames can still give uneven motion.

The device test for this audit calls for **Play** at **3× Smooth 60**, with **Performance → Improved motion interpolation** enabled. The regular performance report includes cumulative matrix-pair counts. Anchored pairs had a matched model. Recovered pairs passed the new jump check after failing the old test. Snapped pairs still failed the jump check. Later checks can still refuse a blend. These counts measure transforms and cannot be read as frame counts.

To run the Android-side regression tests with the host dependencies installed, use

```sh
python3 android/build.py --portable --host-test
bash android/tests/render_options.sh
bash android/tests/pose_stream.sh
TLS_TEST_MOTION_COMPARE=1 bash android/tests/interpolation.sh
```

The first motion pass checks known 0.30 failures. The improved pass checks the walking scenes, mirrored joints, lighting, camera, zoom and twelve vault and jump cases. The full suite also covers 30 and 60 FPS settings, camera cuts, delayed presentation and shader caching. The desktop comparison above used a separate reference build.

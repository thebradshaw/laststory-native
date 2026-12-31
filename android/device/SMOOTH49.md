# Smooth 60 on Android 0.49

These changes are included in [0.49.3](SHADOW493.md), which also fixes motion on simplified shadow models. No game data is supplied. The game still updates at 30 Hz.

## Reproduce a comparison

Use normal Play at your usual resolution with Smooth 60 and Improved motion interpolation enabled. The two independent controls are under Settings → Advanced → Performance. Save each change, launch Play again and repeat the same route. Keep HQ shadows, resolution, texture packs and camera settings the same.

| Interpolation refinements | Interpolate character shadows | Expected motion |
| --- | --- | --- |
| On | On | Current shadow, joint, attachment and geometry corrections |
| Off | On | 0.48 comparison |
| Off | Off | 0.47 comparison |
| On | Off | 0.49 geometry, lighting and camera changes with original caster behaviour |

The first two rows provide the most useful comparison. The second control retains a saved preference from 0.48. The settings apply to Smooth 60. Original 30 and the Native 60 trial are separate paths.

1. Walk sideways in a well-lit area and turn the camera. Look for alternating movement at the feet, hilt, scabbard and projected silhouette.
2. Rotate the character under a strong light. Check whether surface highlights step ahead of the visible rotation.
3. Pan across a torch or glow, then through a doorway or past a reflective floor. Watch for a sudden change of shape, dimming or a one-frame shift.
4. Check the HUD and a camera cut. Exit to the launcher and open Settings → Advanced → Last performance. Keep the two reports if you see a difference.

## What changed

| Change | Scope and fallback |
| --- | --- |
| Lighting normals | A single indexed joint can now drive a verified normal basis, just like a group of joints. Independently authored bases stay intact. |
| CPU deformation | The local vertices and tracked transform advance together for unique, compatible single-matrix draws. Also checks interior movement when boundary vertices and camera placement appear static. Repeated matches, changing texture cells, topology changes, large moves and retained display lists bypass the new path. |
| Camera commands | Consecutive equal views count once in the real pass, replay and previous-frame geometry. Genuinely different views retain the original camera pairing rules. |
| Lights and glows | One consistent distant diffuse source can rotate through the midpoint. Nearby, conflicting, alpha-dependent, spot and specular sources keep their original values. A single translating additive quad can interpolate with stable attributes. Particle batches and recycled shapes remain protected. |
| Shadows and attachments | The 0.48 light projection is retained. An independently moving rigid attachment needs a stable pivot and agreement across its passes. A matching indexed shadow can use the visible mesh’s verified previous joint matrices when a name has been reused. Different geometry keeps the original matching policy. |

The additional checks run on recorded drawing commands. The lighting, vertex and shadow corrections use temporary data for the inserted picture. No additional GPU pass or framebuffer readback is required during gameplay.

## Reading Last performance

The **Refinements** line reports cumulative events for the session. A material can be drawn more than once. Counts describe eligible work and do not identify the player or measure frame rate.

| Counter | Meaning |
| --- | --- |
| normals | Single indexed normal bases updated |
| meshes | Non-additive vertex buffers blended by the new path |
| views | Redundant real camera loads folded into the existing view |
| lights | Draws given a midpoint light vector |
| glows | Isolated additive quads blended |
| attachments | Rigid caster draws using a verified attachment |
| skin shadows | Indexed caster draws using verified mesh history |

The **Shadows** line counts all sampled offscreen candidates, tagged draws, pairs and blended caster draws. A zero count can simply mean that a scene did not use one of these paths. The two lines are separate from display timing.

## Validation

The 3× Mesa GLES fixture measures projected edges and lighting values directly. The stationary edge held at 888 px throughout the cancellation test. Combined mesh and transform movement advanced 12 px per picture, replacing alternating 18 and 6 px steps. Single-joint shading matched the reference exactly. The rotating-light test stayed within one level out of 255. The repeated-view test included a genuinely different camera as a negative control. Shadow tests cover a moving camera and light, rigid attachments, a recycled palette name, conflicting joints and unchanged HUD draws.

The nine audit captures with refinements off matched the 0.48 sample values. These checks use synthetic data. Device performance and the number of affected in-game surfaces remain to be verified.

## Developer reproduction

Use the tagged [device source](README.md#rebuilding-the-release). With the host dependencies installed, run the following at the repository root.

```sh
python3 android/build.py --portable --host-test
bash android/tests/source.sh
bash android/tests/restart.sh
TLS_TEST_MOTION_COMPARE=1 bash android/tests/interpolation.sh
```

The two renderer patches apply in order after the HD upload patch. The earlier SHADOWS.md describes the 0.48 baseline. The 0.49 changes above supersede its rigid-only exclusion for verified attachments.

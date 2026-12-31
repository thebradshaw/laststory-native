# Character shadows in Smooth 60

> Historical test notes. For the released fix and current instructions, see [0.49.3 player shadows](SHADOW493.md).

Notes from the 0.48 prototype built on v0.47.

## Compare the same scene

Use Smooth 60 and Improved motion interpolation. Leave resolution and HQ shadows at their usual settings. In Settings → Advanced → Performance, **Interpolate character shadows** defaults to on. Save the setting and start Play. Walk sideways across a brightly lit flat surface, then pan the camera while walking. Look at the separation between the feet and the projected silhouette. Also try a stationary pose and a turn. Exit to the launcher, disable only the shadow option, save and repeat.

Under Settings → Advanced → Last performance, the Shadows line gives cumulative counts for inserted pictures with the option enabled. Counts cover all eligible actors, including companions. Each material can draw the same body several times.

| Count | Meaning |
| --- | --- |
| Offscreen | Orthographic draws feeding a texture sampled in a perspective pass, including filters. |
| With model tags | The draw has named rows and a model identity on the first row. |
| Paired | Every used joint has a consistent indexed match at both endpoints under one camera. |
| Blended | At least one joint moved and the full draw passed the light checks. |

If a moving character still vibrates, retain the Shadows line, the level and the HQ shadows setting. Zero blended draws means this session has no confirmed corrections. A positive count alone cannot identify which actor received one.

## Renderer change

In 0.47 each intermediate picture used the new tick's orthographic poses. This keeps HUD elements stable, but draws the player silhouette one half-step ahead of the interpolated player. The ground still needs the new tick's light because its projection coordinates use that light.

During the real frame the renderer records which texture copies actually reach perspective materials, including intermediate filters and repeated writes to an address. On replay it pairs indexed joints by instance and tag against the completed perspective pose history. This works when the caster is submitted before the camera. Each camera transform is removed to recover the world poses W0 and W1. The ordinary motion code supplies the halfway pose Wh.

The current caster matrix S1 gives the current light transform L1 = S1 × inverse(W1). Every used joint must agree with this transform. The draw uses S1 + linear(L1) × (Wh − W1), which is equivalent to L1 × Wh and avoids a second subtraction of large world translations. The change stays in a temporary position palette for this draw. The receiver, real frames, HUD, game timing and shadow quality are unchanged.

Unmatched bones, rigid-only shapes, mixed owners, missing views, teleports and inconsistent lights retain the original pose. A different shadow path in the game may still need separate treatment.

## Reproduce the checks

Apply the supplied source patch to v0.47 and use the existing Android device build instructions with the optional `--shadow-test` flag for the second package. With the portable host build and Mesa installed, run the following from the project root.

```sh
python3 android/build.py --portable --host-test
TLS_TEST_MOTION_COMPARE=1 TLS_TEST_ATTACHMENT_ONLY=1 bash android/tests/interpolation.sh
bash android/tests/source.sh
bash android/tests/restart.sh
```

The synthetic 3× test reads the shadow texture, projected ground, player and HUD over eight real ticks and seven midpoints per case. With a fixed camera the original shadow steps are +24 and 0 pixels, corrected to +12 and +12. With the camera and light moving they are +21 and −3, corrected to +9 and +9. A disabled toggle reproduces the original result. A two-joint rotated light test checks whole-draw rejection and texture provenance. These are host measurements. On-device visual coverage and frame times remain to be checked.

# Smooth 60 scenery checks for Android 0.34

## What the recording shows

During a camera turn the distant torch disappears behind a moving stone edge at 0.974, 1.040 and 1.274 seconds. The brightest pixel around the torch falls from 255 in each neighbouring frame to 123, 130 and 116 respectively. At 3.105 seconds the nearer torch remains visible while part of the wall and ground behind it disappears. Each event lasts one recorded frame. All four land on the same alternating set of frames, consistent with the interpolated pictures.

A screen recording contains no draw IDs. These tests reproduce ways of making those errors with controlled inputs. Confirmation in the original room still needs a device run.

## How the renderer decides

- A single draw name can be reused for distant sections. After the jump guard fires, ordinary draws need a second consistent step to recover a large move. Indexed skeletal motion retains its own depth and root checks.
- Rigid pieces keep the shape identifier as well as the model and matrix address. The root and camera still determine motion for the entire pose. Indexed skin retains the same row key across shapes. A newly visible rigid shape without its own history follows root translation for one midpoint.
- For groups of up to 16 ordinary loads with the same name, the renderer reserves uniquely matching world positions before a new effect can claim a neighbour by orientation. Shared pivots and ambiguous copies use the existing matcher. The search runs only for a group with an unresolved match and caches its result for the current view and replay.
- Only the original pass saves the texture that existed before a framebuffer copy. An interpolated replay can no longer move a newly created glow texture out of the real frame. This separate fix also applies when the older motion setting is selected.

## Regression tests

Mesa GLES rendered a panning camera at 3× with a stationary bright rectangle. At each game tick the only visible stone marker switches sides. Nothing in the source pictures covers the bright rectangle. The test reads all 13 originals and 12 intermediate pictures from a 1920 × 1344 target.

| Fixture | 0.23 | 0.33 | 0.34 |
| --- | ---: | ---: | ---: |
| Torch hidden on ordinary tag reuse | 0/12 | 12/12 | 0/12 |
| Peak ordinary pillar error | 0 px | 80 px | 0 px |
| Torch hidden on rigid shape reuse | Separate shape tags | 12/12 | 0/12 |
| Rotating sheets, six cases, peak world error | 0 | 0.075 | 0 |
| Arrival before a survivor, two cases, peak world error | 0.150 | 0.075 | 0 |

The 0.23 renderer predates the pose command. The rigid test uses each newer hook’s row key with a synthetic owner and two shapes. The rotating-sheet cases check matrix centres under a stationary or panning camera. The texture test checks exact RGBA pixels and dimensions after first use and repeated writes. All eleven [pose fixtures](MOTION.md) retained their 0.33 marker errors to three decimals.

Run on Linux with the host dependencies available.

```sh
python3 android/build.py --portable --host-test
TLS_TEST_MOTION_COMPARE=1 TLS_TEST_ATTACHMENT_ONLY=1 bash android/tests/interpolation.sh
```

## Phone check

Keep 3× Smooth 60 and improved motion enabled. Run past the near torch, keeping the other torch in view. Turn back and watch the wall through the gap beside the bracket. The flame itself should still flicker. Watch the silhouette where the stone crosses the light. If it still pops, a short marked capture from **Performance → Record glitch** can distinguish original frames from interpolated frames.

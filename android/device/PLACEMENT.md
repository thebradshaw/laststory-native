# Smooth 60 scenery regression in Android 0.35

The older torch test alternates which of two stones is visible. That misses a more difficult case. Both stones can stay on screen while their identifiers trade places. Interpolating those identifiers moves the stones together, uncovering the background and sometimes obscuring a light. A character and a room can both own a palette of transforms. A stationary model origin alone cannot establish that every piece of that model should move as one skeleton.

## What changed

- Rigid loads preserve the caller, shape, source address and register context. A rigid attachment can use the shared pose only if the same model has indexed transforms in both frames in the same view. Otherwise the renderer applies the independent position checks from 0.23.
- During an interpolated perspective draw, a moving single transform can be contradicted by evidence of a stationary mesh. The renderer compares view, rows, vertex data and world transform against the previous frame. It limits the candidate list to 64. On a match, the camera still moves and the correction lasts only for that draw. Multiple-transform skins are excluded.
- Turn off **Improved motion interpolation** to use 0.23 position matching across the scene. This keeps the new presenter, shader management and device cache. The newer weapon corrections are disabled in that mode.

## Reproduction

After building the Linux host tests, run the focused suite with Mesa.

```sh
TLS_TEST_MOTION_COMPARE=1 TLS_TEST_ATTACHMENT_ONLY=1 bash android/tests/interpolation.sh
```

Each new case pans a camera past two identical stationary stones and changes their identifiers on ticks 4, 7 and 11. The test reads pixels from all 13 source pictures and 12 interpolated pictures at 1920 × 1344. The table counts the interpolated pictures in which the light was incorrectly occluded. The 0.34 renderer received the same synthetic commands, including the new rigid marker in the first row. Its own rigid model hook used the indexed marker represented by the second row.

| Reassigned identifier | 0.34 renderer | 0.35 default |
| --- | ---: | ---: |
| Rigid | 6/12 | 0/12 |
| Indexed | 6/12 | 0/12 |
| Ordinary | 4/12 | 0/12 |

The largest measured pillar error in these tests fell from 30 to 0 pixels. Both earlier torch cases also passed. Separate tests cover 90° and 180° turns after rest with indexed transforms in either, neither or both frames. The character motion checks include grip and blade motion, joints, vaults and teleports.

For an independent comparison, provide a staged 0.23 Android tree with its original runtime source at `build/android/stage/wiikit/runtime/video.cpp`. The test compiles both renderers separately using the same host support objects.

```sh
bash android/tests/classic_motion.sh /path/to/staged-0.23
```

The 0.35 classic option matched 0.23 on all 52,031 tested position transforms, including the acceptance masks and the twelve matrix words. This covers synthetic command streams in five camera scenarios. It does not establish pixel parity for the full game. The original phone video contains no draw identifiers, so a successful host test cannot establish that every disappearance in the recording has the same cause.

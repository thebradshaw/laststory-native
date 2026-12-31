# Testing primitive restart in 0.47

Install the signed [0.47 APK](https://github.com/JS-linger/last_story_android_port/releases/tag/v0.47) over your existing public installation. Keep your app data. Primitive restart is on by default and requires **Batch graphics calls**. It combines short strips of triangles into a single draw call where possible.

To report a slowdown, start with your usual settings and replay the scene that gave you trouble. Include your device, resolution, frame rate mode, location in the game and whether a texture pack is active. If you only have time for one recording, leave primitive restart on. Keep images and game files private.

## Run the comparison

1. For a comparison with the S25 Ultra run, use **3×** and **Smooth 60**. Use normal **Play**. Warm up the scene once so shader compilation is comparable.
2. In **Settings → Advanced → Performance**, keep **Batch graphics calls**, **Even frame pacing**, **Dedicated presentation thread** and **Record frame timings and motion samples** on. Leave thumbnails off. Turn **Primitive restart** on and save. It defaults to on.
3. Load a busy scene and follow the same route for 30–60 seconds, including a camera turn toward newly visible characters. If you want to mark a hitch, enable **Show FPS and render time** before launching and tap **Mark** when it happens. Look for stray triangles, missing faces and flicker, especially during motion.
4. Return to the launcher. **Settings → Advanced → Last performance** shows the submission path and multi-piece call totals from the log. Select **Export trace** and save a ZIP without images before the next Play. Name the file `restart-on.zip`.
5. Switch off **Primitive restart** only. Keep batching, graphics, refresh rate, power mode, saves and any texture pack the same. Replay the same scene and export `restart-off.zip`. Repeat in reverse order if the results vary.

If the driver already offers **Multi-draw strips**, that path keeps priority. A zero reduction is expected there. An **Individual strip calls** report means the older fallback is active. A busy buffer or unsupported group can also use individual calls during a restart run.

## Read the results

Each timing ZIP includes `draws.csv` when the optional counter buffer is available. Benchmark ZIPs also include one CSV per recorded pass. Standard benchmark presets override user settings, so use normal Play for the on/off comparison.

The CSV covers only multi-piece GX draws. It excludes single-piece draws, already cached indexed meshes and post-processing. The renderer records deltas since the preceding enqueue. Both passes may count toward the first picture of a real/interpolated pair. Sum by `gameFrame` for frame totals. Join `id` to the picture ID in the timing report to inspect screen gaps. The trace keeps up to 16,384 recent pictures. The launcher summarises logged reporting intervals, so its time range can differ.

- `pieces` and `groups` count the input runs and state-compatible submissions.
- `legacyCalls` models the 0.46 path for those exact inputs, including its existing list, quad and EXT merges.
- `actualCalls` counts GL draw calls issued at the driver boundary.
- `restartGroups`, `restartPieces`, `restartCalls` and `restartIndices` count successful restart work, including delimiter indices.
- `fallbackGroups` and `fallbackCalls` count groups split into individual calls.
- `stripPieces` and `fanPieces` count triangle strip and fan inputs.

For the percentage saved, divide total calls avoided by total modeled calls. Avoid averaging per-row percentages. The modeled comparison measures submission count only. Compare measured screen gaps, GPU pressure and missed midpoints across runs to assess performance.

Use Python 3.12 or newer. Put the ZIPs in a working folder outside the repository alongside [gameplay_trace.py](../tools/gameplay_trace.py) and [benchmark_trace.py](../tools/benchmark_trace.py). Run these commands there.

```sh
python3 gameplay_trace.py --input restart-on.zip --out review-on
python3 gameplay_trace.py --input restart-off.zip --out review-off
```

Open each output folder's `index.html` and select **Peak multi-piece calls**. The same folder includes `summary.txt` and `frames.csv`. Use `benchmark_trace.py` for benchmark ZIPs.

## Source and tests

Follow the [device build guide](README.md#rebuilding-the-preview) from this checkout. Developers can add `--restart-test` to also build a separate test app with its own storage. That app needs its own import and compilation. Keep signing keys outside the project.

Run `bash android/tests/source.sh` and `sh android/tests/restart.sh` for the source suite and the ES 3.2 test. The latter compares individual draws with restart, checks the GL state and verifies fallback when index pages are busy. Host pixel comparisons do not predict Adreno performance.

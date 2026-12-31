# Android 0.5.1 · Smooth 60 bridge test

> Historical test notes. See [0.5.2](PACING052.md) for the released changes and [installation instructions](README.md#installation).

This ARM64 test build uses version code 57. Sign it with the original key and install over 0.5. Keep the app and its data in place. The package, save paths and translated object cache are unchanged. Wait for **Play** while the launcher checks the import and relinks the runtime.

## One test on the Odin 3

1. Keep the same 3×, Smooth 60 and HD settings as the last run. Leave **Steady scene transitions** and **Adjust late midpoints** on. Leave detailed shadow recording off.
2. Use ordinary **Play**. Once the scene settles, pan steadily in each of the two bridge locations for around 25 seconds. Continue for another 15–20 seconds after the second pan. Watch the distant railings for uneven movement, especially towards the end of the second pan.
3. Return to the launcher. Before another run replaces the trace, open **Settings → Advanced → Last performance → Export trace**. Save the timing ZIP without images. No screen recording is needed.

**Drift compensation** counts pictures on the stable output clock. **Display targets** counts aligned presentation requests and reports the peak extra buffer in milliseconds. **Surface request** shows the rate requested successfully through the Android API. A value near 120 Hz does not establish that Android displayed pictures on those intermediate refreshes. Compare the display intervals with the app swap intervals in the trace. These lines appear only when the relevant path runs.

## What changed, in test order

1. **Keep the clock through irregular deliveries.** Near 78 seconds in the 0.5 trace, eight long/short pairs were mistaken for a loss of timestamps. Valid deliveries now keep the clock alive. Only regular intervals contribute to the frequency estimate. Genuine signal loss, insufficient regular samples, scene cuts and incompatible rates still disengage compensation.
2. **Give late interpolated pictures time to arrive.** During compensation, if three of the last eight midpoints have less than 2 ms to spare, the presenter can add 0.25 ms per pair, up to 10 ms. It releases 0.125 ms at a time when the queue is full or arrivals stay comfortably early. This trades a small increase in typical queue time for fewer missed deadlines.
3. **Align presentation requests to the measured refresh cycle.** After enough clean samples, the presenter centres each eligible Android timestamp between estimated refresh boundaries. If long holds persist despite spare GPU and latch time, Android 12 or newer can receive a seamless request for a compatible near-120 Hz mode at the same resolution. The app still renders about 60 pictures per second. Game speed, audio speed, interpolation fractions and render pass count are unchanged.

## Trace replay

The original schedulers reproduced all 6,028 swap starts in the latest Odin trace and all 5,554 in the earlier one. The table uses the latest recording's arrivals and service times. The second pan counts midpoints that entered the queue after their deadline. The gameplay total counts those the presenter took from the queue over 1 ms past their deadline. The swap intervals measure app submissions. Actual display timing needs a device test.

| Odin 3 window | Metric | 0.5 | 0.5.1 replay |
| --- | --- | ---: | ---: |
| Second pan, 56–78 s | Late arrivals out of 660 | 220 | 0 |
| Second pan | 99th percentile swap interval | 19.45 ms | 16.99 ms |
| Second pan | Median queue time | 8.50 ms | 11.63 ms |
| Gameplay, 24.48 s to end | Midpoints dequeued over 1 ms late | 136 | 2 |
| Gameplay | 99th percentile swap interval | 18.81 ms | 16.93 ms |
| Gameplay | Median queue time | 12.76 ms | 14.24 ms |
| Gameplay | 95th percentile queue time | 28.24 ms | 24.50 ms |
| After the second pan, 80.2–100.8 s | 99th percentile swap interval | 16.73 ms | 16.92 ms |

The clock stayed engaged through the burst. All eight affected midpoints arrived at least 2.26 ms early. Both Odin replays had zero gameplay evictions. The earlier 0.49.3 recording originally lost eight midpoints in each pan. Early evictions outside gameplay remain on both recordings.

Across 21 Galaxy S25 Ultra captures and benchmark passes, all 139,204 swap deadlines, targets and spacing decisions matched the baseline. All 1,890 paired S25 arrival-jitter trials also matched.

The Odin trace shows a regular interval of about 16.48 ms against a roughly 16.67 ms output period. If Android allows intermediate refreshes, the occasional 33 ms hold could become two separate intervals of about 24.72 ms. If Android keeps using alternate refreshes, the longer holds can remain. Neither outcome is established by scheduler replay.

## Source

The v0.5.2 source includes these changes. Follow [SIGNING.md](../../SIGNING.md) for build instructions. The clock, delivery statistics and trace tests are in `android/tests`. Private captures are excluded.

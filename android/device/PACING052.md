# Android 0.5.2 · Smooth 60 and game language

Install [the signed APK](README.md#installation) over the existing app. Keep your data in place and wait for **Play** while the launcher checks the import and relinks cached ARM64 code. If you already have the signed 0.5.2 build with version code 58, you are up to date.

## On-device results

These three bridge runs on the AYN Odin 3 used the same graphics and performance options. The figures cover active field gameplay only. The camera paths and run lengths differed.

| Odin 3 gameplay | 0.49.3 | 0.5.1 | 0.5.2 |
| --- | ---: | ---: | ---: |
| Measured display time | 75.33 s | 70.57 s | 55.59 s |
| 99th percentile app swap interval | 19.44 ms | 18.79 ms | 16.92 ms |
| 99th percentile display interval | 32.96 ms | 24.73 ms | 24.72 ms |
| Display intervals over 25 ms | 75 of 4,496 | 4 of 4,232 | 3 of 3,334 |
| Pictures evicted from the queue | 20 | 0 | 0 |

The largest reduction in long display intervals came before 0.5.2. Between 0.5.1 and 0.5.2, the share of interpolated frames starting more than 1 ms late fell from 139 of 2,119 (6.56%) to 6 of 1,669 (0.36%). The display still showed some 24.7 ms intervals. The adaptive buffer peaked at 6 ms during the 0.5.2 session. Smoother app submissions alone cannot guarantee perfectly even motion.

## Test both changes in one bridge run

1. Open **Settings → Game language**, select **Français** or **Español** and choose **Save**. Keep the voice setting and graphics from the previous run. The Android launcher stays in English.
2. Use regular **Play**. Check the game menus and a line of dialogue. Load the same save and repeat both bridge pans in Smooth 60 at 3×. Leave timing capture enabled and shadow recording off. Keep panning past the point where the second pan used to become uneven, then continue playing for another 15 seconds.
3. Return to the launcher. Before starting another game, open **Settings → Advanced → Last performance → Export trace** and save the timing ZIP without images. A new run replaces the trace.

For a quick follow-up, switch to the other language and then back to **English** on separate launches. No reimport or recompilation is needed for a language change. Japanese voices are controlled separately. If the text looks wrong with that patch enabled, check the same screen with English voices because the patch also replaces some text files.

## What changed

- The Smooth 60 presenter now accounts for the difference between the game's clock and the display timing estimate on both pictures of a pair. At 59.94 versus 60 Hz the previous deadlines could drift by roughly 1 ms each second. Game speed, audio timing and animation sampling are unchanged.
- When interpolated pictures regularly arrive close to their deadlines, the adaptive buffer can grow to 16 ms, up from 10 ms. It shrinks when arrivals recover or the queue fills. The trace now records the full buffer range and when the game clock falls back to the NTSC rate.
- The launcher saves the selected language and passes it to WiiKit on each launch, including a return to English. Benchmarks retain their separate English configuration. A startup test switched the Wii language through English, French, Spanish and back, with the rest of the Wii configuration and a synthetic save unchanged. In-game text and subtitles need a device check.

## Offline regression results

The replay used the original arrival times and measured service costs. These results describe app scheduling. Actual display timing, input feel and the effect of Android's compositor require a device test.

| Odin 3 capture from 0.5.1 | 0.5.1 | 0.5.2 replay |
| --- | ---: | ---: |
| Gameplay interpolated frames starting over 1 ms late | 139 of 2,119 | 4 of 2,119 |
| Gameplay 99th percentile swap interval | 18.76 ms | 16.93 ms |
| Pan at 62.6–75.8 s, interpolated frames starting over 1 ms late | 111 of 396 | 0 of 396 |
| Pan, 99th percentile swap interval | 19.93 ms | 16.93 ms |
| Pan, median time in the app queue | 7.97 ms | 10.46 ms |
| Pan, 95th percentile time in the app queue | 18.82 ms | 23.35 ms |

The latest replay had no drops. Two interpolated frames in that pan still entered the queue slightly late. Both started within 1 ms of their deadlines. Older traces do not record every fallback of the game clock. The table uses the conservative replay without inferring missing fallback events.

The baseline reproduced all 155,853 recorded swap deadlines, presentation targets and spacing decisions across three Odin 3 captures (0.49.3, 0.5 and 0.5.1) and 21 Galaxy S25 Ultra gameplay or benchmark passes. The candidate produced the same drop counts as 0.5.1 on each Odin capture, including 90 arrival jitter trials per capture. All 139,204 S25 swaps and 1,890 S25 jitter trials matched 0.5.1. The previously recorded 0.49.2 shadow test also produced identical results to 0.5.1 across 336 casters.

## Source

The [v0.5.2 source](https://github.com/JS-linger/last_story_android_port/tree/v0.5.2) includes the earlier [0.5](PACING05.md) and [0.5.1](PACING051.md) changes. Follow [SIGNING.md](../../SIGNING.md) to rebuild. The embedded licence notice refers to the testing kit used before release. No separate patch is needed.

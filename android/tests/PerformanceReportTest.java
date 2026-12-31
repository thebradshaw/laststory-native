package org.laststory.nativeport;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public final class PerformanceReportTest {
    private static final String HEADER = "Android 0.6: static NDK translation, direct uploads requested, FPS display on, batching on\n";
    private static final String ACTIVE = "perf: 5.0 fps (5 in 1.00s) links 3 | per frame: draws 1086 render 196.4 present 7.2 readback 1.9 queue 147.0 idle 2.1 ms | CPU app 103% render 48% | ARM64 blocks 0\n";
    private static final String STAGES = "perf: renderer per frame ms | shaders 2.0 state 3.1 uniforms 1.0 textures 0.5 vertices 0.1 draw 180.9 copy 0.4 upload 0.5 | batches 460 pieces in 321 calls\n";
    private static final String AUDIO = "audio: 1001 blocks dropped (the device is behind)\n";
    private static final String PAUSE = ACTIVE.replace("5.0 fps (5", "0.0 fps (0").replace("per frame:", "interval:");
    private static final String READY = ACTIVE.replace("5.0 fps (5", "30.0 fps (30").replace("196.4", "8.6");
    private static final String GRAPHICS = "graphics: 2.5x, 60 interpolated, bloom 50%, HQ shadows 1, grading 0, soft DOF 1, half rays 0\n";
    private static final String OUTPUT = "perf: output 60.0 fps | middle 30.0 fps | drops 0 behind 0 cuts 0 | GPU pending 0 of 30 peak 0 errors 0\n";
    private static final String SLOW = "perf: output 54.0 fps | middle 24.0 fps | drops 2 behind 3 cuts 1 | GPU pending 12 of 29 peak 4 errors 1\n";
    private static final String DIRECT = "perf: streams Direct | writes per frame direct 1086 range 0 staged 0 | 1.24 MiB transfer 0.00 ms | uniform binds 122 in 0.07 ms\n";
    private static final String PREPARE = "shaders: ready 143, linked 30, warmed 142, 610 ms, mode prepare and learn\n";
    private static final String PACING = "pacing: even 60\n";
    private static final String TIMING = "perf: timing | gaps 0 over 25 ms worst 19.3 ms | swap max 3.5 ms | shader max 0.1 ms | learned 0 fallback draws 0\n";
    private static final String HITCH = "perf: timing | gaps 2 over 25 ms worst 84.6 ms | swap max 1.8 ms | shader max 56.4 ms | learned 3 fallback draws 127\n";
    private static final String EVEN = "perf: cadence | intervals 60 short 0 late 0 | mean error 0.25 ms | peak queue 2 | target 16.68 ms | scheduled 60\n";
    private static final String UNEVEN = "perf: cadence | intervals 20 short 2 late 4 | mean error 3.25 ms | peak queue 4 | target 16.68 ms | scheduled 17\n";
    private static final String DISPLAY = "perf: display | intervals 60 short 0 late 0 | gaps 0 worst 16.70 ms mean error 0.20 ms | unavailable 1 | refresh 120.00 Hz | thread drops 0\n";
    private static final String LATE = "perf: display | intervals 20 short 1 late 3 | gaps 2 worst 33.33 ms mean error 1.40 ms | unavailable 2 | refresh 120.00 Hz | thread drops 2\n";
    private static final String TIMER = "perf: display | intervals 0 short 0 late 0 | gaps 0 worst 0.00 ms mean error 0.00 ms | unavailable 0 | refresh 0.00 Hz | thread drops 1\n";
    private static final String PICTURE = "perf: hitch | gap 33.33 ms middle queue 3 age 21.01 ms late 2.34 ms swap 0.81 ms prior 34.80 ms GPU lead 9.00 ms latch lead 2.21 ms\n";
    private static final String SYNC = "perf: sync | matched 60.073 Hz | prepared 59 | consecutive skips 0\n";
    private static final String PAIRS = "perf: pairs | mode 0.16 | spaced 7 recovered 1 | middle timestamps 28 valid 2 invalid run 2\n";
    private static File log;

    private static String read(String input) throws Exception {
        Files.write(log.toPath(), input.getBytes(StandardCharsets.UTF_8));
        return PerformanceReport.read(log);
    }

    private static void check(String report, String... fragments) {
        for (String f : fragments) {
            if (!report.contains(f)) throw new AssertionError("Missing " + f + "\n" + report);
        }
        if (report.contains("NaN") || report.contains("audio:") || report.length() > 2000)
            throw new AssertionError("Unbounded or invalid summary (" + report.length() + ")\n" + report);
    }

    private static void checkAudio() throws Exception {
        String version = HEADER.replace("0.6", "0.46");
        String restart = HEADER.replace("0.6", "0.47") + "ES strips: primitive restart (16-bit)\n"
                + READY + "perf: multi-piece | legacy 100 actual 10 restart groups 5 individual 2\n"
                + READY + "perf: multi-piece | legacy 20 actual 20 restart groups 0 individual 20\n";
        check(read(restart), "TLS 0.47", "Primitive restart", "30 issued / 120 estimated without restart",
                "75.0% fewer calls · 5 restart groups");
        String balanced = "audio: output Balanced AAudio 48000 Hz 768 frames\n";
        String original = "audio: output Original AAudio 44100 Hz 256 frames\n";
        String compat = "audio: output Compatibility openslES 48000 Hz 1024 frames\n";
        String start = "audio: health queue 101 ms underruns 0 dropped 0\n";
        String last = "audio: health queue 82 ms underruns 2 dropped 37\n";
        String disconnect = "ERROR: aaudio: Audio device triggered error -899 (AAUDIO_ERROR_DISCONNECTED)\n";
        String shortLog = version + balanced + start + READY + STAGES;
        check(read(shortLog), "TLS 0.46", "Draw stages sampled 1 in 8",
                "Audio · Balanced · AAudio · 48000 Hz · 768 frames",
                "Audio queue · 101 ms · Underruns 0 · Dropped blocks 0");
        if (!PerformanceReport.logExcerpt(log).equals(shortLog)) throw new AssertionError("Short audio log changed");
        check(read(version + original), "Audio · Original · AAudio · 44100 Hz · 256 frames", "No active frames");
        String invalid = "audio: output Balanced PrivateReceiver 48000 Hz 768 frames\n"
                + "audio: health queue 999 ms underruns 7 dropped \n"
                + "audio: health queue 888 ms underruns 1 dropped 12345678912345\n";
        String report = read(version + original + start + disconnect + compat + last.repeat(3)
                + invalid + disconnect + AUDIO.repeat(3000) + READY + DISPLAY);
        check(report, "Audio · Compatibility · openslES · 48000 Hz · 1024 frames",
                "Audio queue · 82 ms · Underruns 2 · Dropped blocks 37", "AAudio disconnects · 2");
        String excerpt = PerformanceReport.logExcerpt(log);
        if (!excerpt.contains(compat + last + "audio: AAudio disconnects 2\n")
                || !excerpt.endsWith(DISPLAY) || excerpt.length() > 27000)
            throw new AssertionError("Missing or unbounded audio telemetry in long log");
        for (String text : new String[]{report, excerpt}) {
            for (String stale : new String[]{"Original", "101 ms", "PrivateReceiver", "999 ms", "888 ms"})
                if (text.contains(stale)) throw new AssertionError("Unexpected audio field " + stale);
        }
        if (read(version + invalid + AUDIO).contains("Audio"))
            throw new AssertionError("Malformed or historical messages counted as measurements");
    }

    public static void main(String[] args) throws Exception {
        log = new File(args[0]);
        checkAudio();
        check(read(HEADER.replace("0.6", "0.45") + READY + STAGES),
                "TLS 0.45", "Draw stages sampled 1 in 8");
        String pack = HEADER + "hd textures: 125 pictures found in /private/hdtextures\n";
        check(read(pack + READY), "HD textures · No replacements drawn");
        check(read(pack + "hd textures: first replacement drawn\n" +
                "hd textures: upload failed (505), keeping original texture\n" + READY.repeat(200)),
                "HD textures · In use", "Some textures failed to load");
        String textureExcerpt = PerformanceReport.logExcerpt(log);
        if (!textureExcerpt.contains("HD textures · In use") || textureExcerpt.contains("/private/hdtextures") ||
                textureExcerpt.length() > 27 * 1024) throw new AssertionError("Incorrect HD status in long log");
        if (read(HEADER + READY).contains("HD textures")) throw new AssertionError("No pack selected");
        String trial = HEADER.replace("0.6", "0.10") + GRAPHICS.replace("60 interpolated", "native 60 trial (save copy)")
                + READY.replace("30.0 fps (30", "60.0 fps (60") + OUTPUT.replace("middle 30.0", "middle 0.0");
        check(read(trial), "TLS 0.10", "native 60 trial (save copy)", "Game 60.0 FPS", "Output 60.0 FPS",
                "Interpolated 0.0 FPS");
        StringBuilder old = new StringBuilder(HEADER + "ES rings: coherent streaming available\n");
        for (int i = 0; i < 3; ++i) old.append("ES rings: storage rejected (500), using staging\n");
        old.append("ES strips: individual calls\n").append(PAUSE);
        for (int i = 0; i < 5; ++i) old.append(ACTIVE).append(AUDIO).append(STAGES);
        old.append(PAUSE).append(STAGES);
        for (int i = 0; i < 25; ++i)
            old.append(ACTIVE.replace("5.0 fps (5", "30.0 fps (30").replace("1086", "90").replace("196.4", "10.8"));
        old.append(ACTIVE.replace("1086", "0")).append(ACTIVE.replace("1.00s", "62.00s"));
        for (int i = 0; i < 12000; ++i) old.append(AUDIO);
        String result = read(old.toString());
        check(result, "TLS 0.6", "static NDK translation", "staging fallback", "GL 0x500", "Individual strip calls",
              "20 samples", "30.0 FPS", "10.8 ms render", "5 consecutive samples", "5.0 FPS",
              "196.4 ms render", "Draw 180.9", "460 pieces in 321", "CPU app 103%");
        if (result.contains("direct (coherent)")) throw new AssertionError("Rejected stream marked as active");

        String hybrid = HEADER.replace("0.6", "0.7").replace("static NDK translation", "ARM64 hot blocks");
        result = read(hybrid + "ES rings: coherent mapping 1024 bytes\nES rings: mapped fallback\n"
                + "ES strips: EXT multi-draw\n" + ACTIVE + STAGES + ACTIVE.replace("196.4", "190.4")
                + "perf: streams Range | writes per frame direct 0 range 52 staged 11 | 1.24 MiB transfer 4.01 ms | uniform binds 122 in 4.50 ms\n"
                + PAUSE + "perf: streams ignored\n");
        check(result, "TLS 0.7", "ARM64 hot blocks", "direct (coherent) + mapped fallback", "Multi-draw",
              "193.4 ms render", "Range 52", "Staged 11", "1.24 MiB written", "Fallback uploads 4.01 ms", "122 uniform binds in 4.50 ms",
              "Draw 180.9", "Readback 1.9", "Queue 147.0");
        result = read(hybrid + "ES rings: allocation rejected (500) for 1024 bytes, trying mapped fallback\n"
                + "ES rings: range map rejected (500), using staging\n" + ACTIVE);
        check(result, "staging fallback", "GL 0x500");
        if (result.contains("mapped fallback")) throw new AssertionError("Unsuccessful mapping marked active");
        check(read(HEADER + "ES rings: coherent streaming available\n" + PAUSE), "unconfirmed", "No active frames");
        check(read(HEADER.replace("requested", "off") + ACTIVE), "staging (direct off)", "1 sample", "5.0 FPS");
        check(read("perf: 1 fps (broken\n" + STAGES), "CPU mode unavailable", "No active frames");
        check(read(""), "No active frames");
        String header = HEADER.replace("0.6", "0.9") + GRAPHICS + "ES rings: coherent mapping 33554432 bytes\n";
        result = read(header + READY + STAGES + DIRECT + AUDIO + OUTPUT + READY + SLOW + PAUSE + SLOW);
        check(result, "TLS 0.9", "2.5x, 60 interpolated, bloom 50%", "HQ shadows on, grading off, soft DOF on, half rays off",
                "Game 30.0 FPS", "Output 57.0 FPS", "Interpolated 27.0 FPS", "Drops 2", "Behind 3", "Cuts 1",
                "GPU pending 12/59 checks", "Peak 4", "Errors 1", "8.6 ms render", "Direct 1086",
                "all passes per game frame", "prior GPU work");
        result = read(header.replace("60 interpolated", "30 original") + READY
                + OUTPUT.replace("60.0 fps | middle 30.0", "30.0 fps | middle 0.0")
                    .replace("of 30 peak 0 errors 0", "of 0 peak 0 errors 2"));
        check(result, "30 original", "Game 30.0 FPS", "Output 30.0 FPS", "Interpolated 0.0 FPS",
                "GPU pending unavailable", "Errors 2");
        // A truncated last line is not a sample of zero GPU backlog or zero output.
        result = read(header + READY + OUTPUT + READY + SLOW.substring(0, SLOW.length()-2));
        check(result, "Output 60.0 FPS", "(1/2 samples)", "GPU pending 0/30 checks", "Peak 0");
        // Counts and peak belong to each window, even when the last output
        // line arrives after the busiest window has already been selected.
        StringBuilder windows = new StringBuilder(header + "ES strips: individual calls\n");
        for (int i = 0; i < 5; ++i) windows.append(READY).append(STAGES).append(DIRECT).append(SLOW);
        windows.append(PAUSE).append(SLOW);
        for (int i = 0; i < 21; ++i)
            windows.append(READY.replace("1086", "510")).append(STAGES).append(DIRECT).append(OUTPUT);
        check(read(windows.toString()), "20 samples", "Output 60.0 FPS", "GPU pending 0/600 checks",
                "5 consecutive samples", "Output 54.0 FPS", "Drops 10", "Behind 15", "Cuts 5",
                "GPU pending 60/145 checks", "Peak 4", "Errors 5");
        String latest = header.replace("0.9", "0.11") + PREPARE + PACING;
        check(read(latest), "TLS 0.11", "prepare and learn", "143 ready, 30 linked, 142 warmed in 610 ms",
                "Pacing · even 60", "No active frames");
        String background = header.replace("0.9", "0.42") + PREPARE
                + "shaders: background linking active\nshaders: background totals 4 promoted, 0 failed\n"
                + "shaders: background totals 21 promoted, 1 failed\n";
        check(read(background + "motion: 200 pairs, 120 anchored, 31 recovered, 5 snapped\n"),
                "Matrix pairs · 200 checked, 120 anchored, 31 recovered, 5 snapped");
        check(read(background + "poses: 14 groups, 0 jumps, 913 blended, 9 affine, 11 carried\n"
                + "poses: malformed\n"), "Poses · 14 checked, 0 jumps · Rows · 913 blended, 9 linear fallbacks, 11 root only");
        String shadowHeader = HEADER.replace("0.6", "0.48") + GRAPHICS;
        result = read(shadowHeader + "shadows: 14 offscreen, 8 owned, 7 paired, 6 blended\n" + READY
                + "shadows: 210 offscreen, 120 owned, 90 paired, 75 blended\n" + STAGES
                + "shadows: 230 offscreen, 130 owned, 95 paired, ");
        check(result, "TLS 0.48", "HQ shadows on", "Draw stages sampled 1 in 8",
                "Shadows · 210 offscreen draws, 120 with model tags, 90 paired, 75 blended");
        if (result.contains("Shadows · 14 ") || read(background).contains("Shadows ·")
                || read(shadowHeader + "shadows: malformed\n").contains("Shadows ·"))
            throw new AssertionError("Report only the last complete shadow totals");
        check(read(shadowHeader + "shadows: 0 offscreen, 0 owned, 0 paired, 0 blended\n"),
                "Shadows · 0 offscreen draws, 0 with model tags, 0 paired, 0 blended");
        String motionHeader = HEADER.replace("0.6", "0.49") + GRAPHICS.replace("\n", ", motion 0.41, ");
        for (String shadow : new String[]{"on", "off"}) {
            for (String refinements : new String[]{"on", "off"}) {
                String settings = "shadow motion " + shadow + ", refinements " + refinements;
                check(read(motionHeader + settings + "\n" + READY + STAGES),
                        "TLS 0.49", settings, "Draw stages sampled 1 in 8");
            }
        }
        String totals = "42 normals, 12 meshes, 8 views, 5 lights, 4 glows, 3 attachments, 0 skin shadows";
        String truncated = "smooth49: 50 normals, 15 meshes, 9 views, 6 lights, 4 glows, 3 attachments, ";
        result = read(motionHeader + "shadow motion off, refinements on\n" + READY
                + "smooth49: 8 normals, 6 meshes, 2 views, 1 lights, 0 glows, 0 attachments, 0 skin shadows\n"
                + STAGES + "smooth49: " + totals + "\n" + truncated);
        check(result, "Refinements · " + totals, "Draw stages sampled 1 in 8");
        if (result.contains("Refinements · 8 ") || read(shadowHeader).contains("Refinements ·")
                || read(HEADER + "smooth49: malformed\n" + truncated).contains("Refinements ·"))
            throw new AssertionError("Report only the last complete refinement totals");
        String bridgeHeader = HEADER.replace("0.6", "0.49.3") + GRAPHICS.replace("\n",
                ", motion 0.41, shadow motion on, refinements on\n");
        String detail = "1 indexed, 2 proxies, 3 missing poses, 4 missing joints, 5 rejected lights, "
                + "6 missing anchors, 7 missing history, 8 receivers";
        String partial = "shadow detail: 2 indexed, 12 proxies, 3 missing poses, 4 missing joints, ";
        result = read(bridgeHeader + READY + STAGES
                + "shadows: 28063 offscreen, 28063 owned, 19516 paired, 14213 blended\n"
                + "shadow detail: " + detail.replace("1 indexed", "0 indexed") + "\n"
                + "smooth49: " + totals + "\nshadow detail: " + detail + "\n" + partial);
        check(result, "TLS 0.49.3 · static NDK translation", "shadow motion on, refinements on",
                "Draw stages sampled 1 in 8", "Shadows · 28063 offscreen draws, 28063 with model tags, 19516 paired, 14213 blended",
                "Shadow detail · " + detail, "Refinements · " + totals);
        if (result.contains("Shadow detail · 0 ") || read(motionHeader + READY).contains("Shadow detail ·")
                || read(bridgeHeader + READY + "shadow detail: malformed\n" + partial).contains("Shadow detail ·"))
            throw new AssertionError("Report only complete shadow diagnostics and keep the latest totals");
        result = read(background + "scenery: 7 centres, 2 arrivals, 0 jumps\n" + READY
                + "scenery: 215 centres, 12 arrivals, 3 jumps\nscenery: 220 centres, 14 arrivals, ");
        check(result, "Scenery · 215 fixed centres, 12 arrivals, 3 rejected jumps");
        if (result.contains("Scenery · 7 ") || read(background).contains("Scenery ·"))
            throw new AssertionError("Report only the last complete scenery totals");
        check(read(background + "placement: 5678 rigid loads, 12 stationary draws protected\n"
                + "placement: incomplete\n"), "Placement · 5678 rigid loads, 12 stationary draws protected");
        check(read(background), "TLS 0.42", "Background shaders · 21 ready in play, 1 failed");
        read(background + "extra data\n".repeat(3000));
        String shaderExcerpt = PerformanceReport.logExcerpt(log);
        if (!shaderExcerpt.contains("21 promoted, 1 failed") || shaderExcerpt.contains("4 promoted, 0 failed"))
            throw new AssertionError("Only the latest background compilation totals should be in the header");
        // Totals, maxima and coverage are independent of output samples and shader links.
        result = read(latest + READY + HITCH + AUDIO + OUTPUT + READY + TIMING + READY
                + HITCH.substring(0, HITCH.length() - 5) + "\n" + PAUSE + HITCH);
        check(result, "Gaps 2 over 25 ms", "Longest 84.6 ms (2/3 samples)", "Max swap 3.5 ms",
                "Max shader lookup 56.4 ms", "Shaders learned 3", "Fallback draws 127",
                "Output 60.0 FPS", "(1/3 samples)", "completed swaps", "until next launch");
        String timed = windows.toString().replace(header, latest).replace(SLOW, SLOW + HITCH)
                .replace(OUTPUT, OUTPUT + TIMING);
        result = read(timed);
        check(result, "Longest active gap · 84.6 ms", "In that 1.00 s sample · 3 links",
                "Max shader lookup 56.4 ms · Max swap 1.8 ms");
        String early = latest + READY + HITCH + (READY + TIMING).repeat(24);
        check(read(early), "Longest active gap · 84.6 ms", "Gaps 0 over 25 ms", "Longest 19.3 ms");
        if (read(latest + READY + TIMING).contains("Longest active gap")) throw new AssertionError();
        check(result, "20 samples", "Gaps 0 over 25 ms", "Longest 19.3 ms", "Max swap 3.5 ms",
                "Shaders learned 0", "Fallback draws 0", "5 consecutive samples",
                "Gaps 10 over 25 ms", "Longest 84.6 ms", "Max swap 1.8 ms",
                "Max shader lookup 56.4 ms", "Shaders learned 15", "Fallback draws 635");
        String original = latest.replace("60 interpolated", "30 original").replace("even 60", "game retraces")
                .replace("prepare and learn", "synchronous");
        check(read(original + READY + HITCH.replace("over 25", "over 50")), "synchronous", "game retraces",
                "Gaps 2 over 50 ms", "Max swap 1.8 ms");
        check(read(latest + READY + TIMING + READY + HITCH.replace("over 25", "over 50")),
                "Gaps 0 over 25 ms, 2 over 50 ms", "Longest 84.6 ms");
        String paced = latest.replace("0.11", "0.12").replace("even 60", "even 60 + EGL");
        // Weight by measured intervals. A partial row or an idle sample contributes nothing.
        result = read(paced + READY + AUDIO + EVEN + READY + UNEVEN + READY
                + EVEN.substring(0, EVEN.length() - 4) + "\n" + PAUSE + UNEVEN);
        check(result, "TLS 0.12", "Pacing · even 60 + EGL", "Uneven 7.5%", "2 short, 4 late in 80 intervals",
                "Target 16.68 ms", "Mean error 1.00 ms", "Peak queue 4 · Scheduled 77 (2/3 samples)");
        String first = EVEN.replace("intervals 60", "intervals 0").replace("scheduled 60", "scheduled 1");
        check(read(paced + READY + first), "No swap intervals", "Scheduled 1");
        check(read(paced + READY + first + READY + UNEVEN), "Uneven 30.0%", "Mean error 3.25 ms", "Scheduled 18");
        check(read(paced + READY + EVEN + READY + UNEVEN.replace("16.68", "33.37")), "Mixed targets", "Uneven 7.5%");
        result = read(paced + READY + UNEVEN.replace("late 4", "late 19") + READY + EVEN.replace("16.68", "0.00"));
        if (result.contains("Uneven") || result.contains("Scheduled")) throw new AssertionError(result);
        check(read(timed.replace(latest, paced).replace(HITCH, HITCH + UNEVEN).replace(TIMING, TIMING + EVEN)),
                "Uneven 0.0%", "1200 intervals", "Scheduled 1200", "Uneven 30.0%", "10 short, 20 late in 100 intervals",
                "Peak queue 4 · Scheduled 85", "5 consecutive samples");
        String threaded = paced.replace("0.12", "0.13").replace("even 60 + EGL", "dedicated + display clock");
        // The display and swap clocks may give very different results for the same sample.
        result = read(threaded + READY + EVEN + AUDIO + DISPLAY + READY + EVEN + LATE + READY + TIMER
                + READY + DISPLAY.substring(0, DISPLAY.length() - 3) + "\n" + PAUSE + LATE);
        check(result, "TLS 0.13", "Pacing · dedicated + display clock",
                "Display · Uneven 5.0%", "1 short, 3 late in 80 intervals", "Gaps 2 over 25 ms · Worst 33.33 ms · Mean error 0.50 ms",
                "Mixed refresh · Missing timestamps 3 · Thread drops 3 (3/4 samples)", "App swaps · Uneven 0.0%",
                "0 short, 0 late in 120 intervals", "Mean error 0.25 ms", "Output counts completed swaps");
        String fallback = "pacing: even 60 + EGL timestamps (fallback)\n";
        result = read(threaded + fallback + READY + TIMING + EVEN + TIMER);
        check(result, "Pacing · even 60 + EGL timestamps (fallback)", "Display timing unavailable",
                "Timer · Missing timestamps 0 · Thread drops 1", "App swaps · Uneven 0.0%");
        if (result.contains("Display · Uneven") || result.contains("dedicated")) throw new AssertionError(result);
        // Keep a change of presenter outside both the initial 96 KiB and final 24 KiB.
        String resumed = threaded + "ES unpack: coherent, 8 x 4 MiB\n" + AUDIO.repeat(3000) + fallback + AUDIO.repeat(1000) + READY + TIMING + EVEN;
        check(read(resumed), "Pacing · even 60 + EGL timestamps (fallback)");
        String excerpt = PerformanceReport.logExcerpt(log);
        if (!excerpt.contains(fallback + "[Last 24 KiB]\n") || excerpt.contains("dedicated")
                || !excerpt.contains("ES unpack: coherent") || !excerpt.contains(GRAPHICS) || !excerpt.endsWith(EVEN) || excerpt.length() > 27000)
            throw new AssertionError("Incorrect pacing or unbounded copied log");
        read(threaded + READY + DISPLAY);
        if (!PerformanceReport.logExcerpt(log).equals(threaded + READY + DISPLAY))
            throw new AssertionError("Short log changed");
        result = read(paced + READY + EVEN + LATE.replace("late 3", "late 20") + READY
                + LATE.replace("gaps 2", "gaps 21") + READY + DISPLAY.replace("120.00", "broken"));
        if (result.contains("Display") || result.contains("Thread drops")) throw new AssertionError(result);
        check(read(timed.replace(latest, threaded).replace(HITCH, HITCH + UNEVEN + LATE).replace(TIMING, TIMING + EVEN + DISPLAY)),
                "Display · Uneven 0.0%", "120.00 Hz · Missing timestamps 20 · Thread drops 0",
                "Display · Uneven 20.0%", "120.00 Hz · Missing timestamps 10 · Thread drops 10",
                "App swaps · Uneven 30.0%", "5 consecutive samples");
        String adaptive = threaded.replace("0.13", "0.14");
        check(read(adaptive.replace("0.14", "0.15") + READY + STAGES + DISPLAY + SYNC),
                "TLS 0.15", "Matched 60.073 Hz", "Draw stages sampled 1 in 8");
        check(read(adaptive.replace("0.14", "0.5") + READY + STAGES + PAIRS.replace("0.16", "0.21")
                + "perf: steady 58 pictures\nperf: steady x pictures\nperf: steady 32 pictures\n"),
                "TLS 0.5", "Drift compensation · 90 pictures");
        for (String version : new String[]{"0.5.1", "0.5.2"}) {
            check(read(adaptive.replace("0.14", version) + READY + STAGES + PAIRS.replace("0.16", "0.21")
                    + "perf: steady 37 pictures\nperf: surface request 120.000 Hz\n"
                    + "perf: aligned 23 pictures lead 6250 us\nperf: aligned 12 pictures lead 500 us\n"
                    + "perf: surface request 0.000 Hz\n"), "TLS " + version, "Drift compensation · 37 pictures",
                    "Display targets · 35 aligned · Peak buffer 6.25 ms", "Surface request · 120.00 Hz",
                    "Draw stages sampled 1 in 8");
        }
        String paired = adaptive.replace("0.14", "0.16");
        String modern = adaptive.replace("0.14", "0.17");
        String overlap = "perf: overlap | priority high | early 28 pressure 2 | pending at dequeue 6 of 58\n";
        check(read(modern + READY + STAGES + LATE + PAIRS.replace("0.16", "0.17") + overlap + SYNC
                   + READY + STAGES + DISPLAY + overlap + overlap.replace("early 28", "early ?")),
                "TLS 0.17", "Frame spacing · 0.17", "GPU · high priority · 56 early submissions · 4 replays skipped",
                "Frames awaiting GPU at dequeue · 12 of 116", "Draw stages sampled 1 in 8");
        check(read(modern.replace("0.17", "0.18") + READY + STAGES + LATE + PAIRS.replace("0.16", "0.18") + overlap + SYNC),
                "TLS 0.18", "Frame spacing · 0.18", "GPU · high priority · 28 early submissions · 2 replays skipped",
                "Frames awaiting GPU at dequeue · 6 of 58", "Draw stages sampled 1 in 8");
        check(read(modern.replace("0.17", "0.21") + READY + STAGES + LATE + PAIRS.replace("0.16", "0.21") + overlap + SYNC),
                "TLS 0.21", "Frame spacing · 0.21", "GPU · high priority · 28 early submissions · 2 replays skipped");
        check(read(modern.replace("0.17", "0.19") + READY + STAGES + LATE + PAIRS.replace("0.16", "0.19") + overlap + SYNC),
                "TLS 0.19", "Frame spacing · 0.19", "GPU · high priority · 28 early submissions · 2 replays skipped");
        result = read(modern + READY + LATE + PAIRS + overlap + SYNC);
        check(result, "Frame spacing · 0.16", "Frames awaiting GPU at dequeue · 6 of 58");
        if (result.contains("early submissions")) throw new AssertionError(result);
        // The run continues across two samples. Sum timestamp counts but keep the longest run.
        String continued = PAIRS.replace("7 recovered 1", "9 recovered 2")
                .replace("28 valid 2 invalid run 2", "26 valid 4 invalid run 6");
        check(read(paired + READY + LATE + PAIRS + SYNC + READY + LATE + continued + SYNC
                + READY + DISPLAY + PAIRS + SYNC), "TLS 0.16", "Matched 60.073 Hz",
                "Frame spacing · 0.16 · 23 adjusted · 4 recoveries",
                "Interpolated timestamps · 8 invalid of 90 · Longest run 6");
        result = read(paired + READY + TIMER + PAIRS.replace("0.16", "0.15")
                .replace("7 recovered 1", "0 recovered 0").replace("28 valid 2 invalid run 2", "0 valid 0 invalid run 0")
                + PAIRS.replace("run 2", "run ") + PAIRS.replace("spaced 7", "spaced 12345678912345"));
        check(result, "Frame spacing · 0.15 · 0 adjusted · 0 recoveries");
        if (result.contains("Interpolated timestamps")) throw new AssertionError(result);
        String free = SYNC.replace("60.073", "0.000");
        String worst = LATE.replace("33.33", "49.94") + PICTURE.replace("33.33", "49.94")
                .replace("middle", "real").replace("34.80", "44.20");
        result = read(adaptive + READY + HITCH + worst + free + (READY + DISPLAY + SYNC).repeat(22)
                + READY + STAGES + LATE + PICTURE + PAUSE + free);
        check(result, "Longest screen gap · 49.94 ms · real", "Queue 3 · Age 21.01 ms · Late 2.34 ms",
                "Swap 0.81 ms · Prior swap 44.20 ms", "GPU lead 9.00 ms · Latch lead 2.21 ms",
                "Longest active gap · 84.6 ms between swaps", "Matched 60.073 Hz", "Draw stages sampled 1 in 8");
        if (result.contains("Prior swap 34.80") || result.contains("Independent NTSC")) throw new AssertionError(result);
        result = read(adaptive + READY + DISPLAY + SYNC + READY + LATE + AUDIO
                + PICTURE.replace("9.00", "-1.00") + free);
        check(result, "Longest screen gap · 33.33 ms · interpolated", "Latch lead 2.21 ms", "Independent NTSC");
        if (result.contains("GPU lead") || result.contains("-1.00") || result.contains("Matched")) throw new AssertionError(result);
        // A missing or mismatched diagnostic must never reuse an older gap's details.
        result = read(adaptive + READY + LATE + PICTURE + SYNC + READY + LATE.replace("33.33", "49.94")
                + PICTURE + free.substring(0, free.length() - 3) + "\n");
        check(result, "Longest screen gap · 49.94 ms", "Matched 60.073 Hz");
        if (result.contains("Prior swap") || result.contains("GPU lead")) throw new AssertionError(result);
        result = read(adaptive + READY + LATE + PICTURE.replace("9.00", "-1.00").replace("2.21", "-1.00") + SYNC + fallback);
        check(result, "Prior swap 34.80 ms", "Pacing · even 60 + EGL timestamps (fallback)");
        if (result.contains(" lead ") || result.contains("Matched")) throw new AssertionError(result);
        check(read(timed.replace(latest, adaptive).replace(HITCH, HITCH + UNEVEN + worst + SYNC)
                .replace(TIMING, TIMING + EVEN + DISPLAY + SYNC)), "Longest screen gap · 49.94 ms · real",
                "Prior swap 44.20 ms", "Matched 60.073 Hz", "5 consecutive samples");
        result = read(header + PREPARE.replace("143", "invalid") + "pacing: " + "x".repeat(5000)
                + "\n" + READY + HITCH.replace("127", "12345678912345") + TIMING.replace("25 ms", "0 ms"));
        check(result, "Game 30.0 FPS");
        if (result.contains("Gaps") || result.contains("Pacing") || result.contains("Shaders")) throw new AssertionError(result);
        result = read(HEADER.replace("0.6", "0.8") + "graphics: " + "x".repeat(5000) + "\n" + ACTIVE
                + SLOW.replace("12 of 29", "12345678912345 of 29"));
        check(result, "TLS 0.8", "Game 5.0 FPS");
        if (result.contains("Graphics") || result.contains("Output")) throw new AssertionError(result);
        System.out.println("PASS   Android latest performance report");
    }
}

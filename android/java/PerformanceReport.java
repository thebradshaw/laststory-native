package org.laststory.nativeport;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.StringJoiner;
import java.util.TreeMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Reads one game session. Retains bounded samples even if shutdown floods the log. */
final class PerformanceReport {
    private static final String N = "(\\d{1,12}(?:\\.\\d{1,3})?)";
    private static final String COUNT = "(\\d{1,12})";
    private static final Pattern HEADER = Pattern.compile("Android (\\d+\\.\\d+(?:\\.\\d+)?): ([^,]{1,72}), direct uploads (\\w+)");
    private static final Pattern GRAPHICS = Pattern.compile("graphics: ([^\\p{Cntrl}]{1,160})");
    private static final Pattern POSES = Pattern.compile("poses: " + COUNT + " groups, " + COUNT
            + " jumps, " + COUNT + " blended, " + COUNT + " affine, " + COUNT + " carried");
    private static final Pattern SHADOWS = Pattern.compile("shadows: " + COUNT + " offscreen, " + COUNT
            + " owned, " + COUNT + " paired, " + COUNT + " blended");
    private static final Pattern SHADOW_DETAIL = Pattern.compile("shadow detail: " + COUNT + " indexed, " + COUNT
            + " proxies, " + COUNT + " missing poses, " + COUNT + " missing joints, " + COUNT
            + " rejected lights, " + COUNT + " missing anchors, " + COUNT + " missing history, " + COUNT + " receivers");
    private static final Pattern REFINEMENTS = Pattern.compile("smooth49: " + COUNT + " normals, " + COUNT
            + " meshes, " + COUNT + " views, " + COUNT + " lights, " + COUNT + " glows, " + COUNT
            + " attachments, " + COUNT + " skin shadows");
    private static final Pattern PLACEMENT = Pattern.compile("placement: " + COUNT + " rigid loads, " + COUNT
            + " stationary draws protected");
    private static final Pattern SCENERY = Pattern.compile("scenery: " + COUNT + " centres, " + COUNT
            + " arrivals, " + COUNT + " jumps");
    private static final Pattern MOTION = Pattern.compile("motion: " + COUNT + " pairs, " + COUNT
            + " anchored, " + COUNT + " recovered, " + COUNT + " snapped");
    private static final Pattern PROMOTED = Pattern.compile("shaders: background totals " + COUNT + " promoted, " + COUNT + " failed");
    private static final Pattern PREPARE = Pattern.compile("shaders: ready " + COUNT + ", linked " + COUNT
            + ", warmed " + COUNT + ", " + COUNT + " ms, mode ([^\\p{Cntrl}]{1,64})");
    private static final Pattern PACING = Pattern.compile("pacing: ([^\\p{Cntrl}]{1,160})");
    private static final Pattern CADENCE = Pattern.compile("perf: cadence \\| intervals " + COUNT
            + " short " + COUNT + " late " + COUNT + " \\| mean error " + N + " ms \\| peak queue " + COUNT
            + " \\| target " + N + " ms \\| scheduled " + COUNT + "$");
    private static final Pattern DISPLAY = Pattern.compile("perf: display \\| intervals " + COUNT
            + " short " + COUNT + " late " + COUNT + " \\| gaps " + COUNT + " worst " + N
            + " ms mean error " + N + " ms \\| unavailable " + COUNT + " \\| refresh " + N
            + " Hz \\| thread drops " + COUNT + "$");
    private static final String LEAD = "(-1\\.00|\\d{1,12}\\.\\d{2})";
    private static final Pattern HITCH = Pattern.compile("perf: hitch \\| gap " + N + " ms (real|middle) queue "
            + COUNT + " age " + N + " ms late " + N + " ms swap " + N + " ms prior " + N
            + " ms GPU lead " + LEAD + " ms latch lead " + LEAD + " ms$");
    private static final Pattern PAIRS = Pattern.compile("perf: pairs \\| mode (0\\.(?:1[56789]|21)) \\| spaced "
            + COUNT + " recovered " + COUNT + " \\| middle timestamps " + COUNT + " valid "
            + COUNT + " invalid run " + COUNT + "$");
    private static final Pattern OVERLAP = Pattern.compile("perf: overlap \\| priority (high|default) \\| early "
            + COUNT + " pressure " + COUNT + " \\| pending at dequeue " + COUNT + " of " + COUNT + "$");
    private static final Pattern ALIGNED = Pattern.compile("perf: aligned ([0-9]{1,9}) pictures lead ([0-9]{1,5}) us");
    private static final Pattern VOTE = Pattern.compile("perf: surface request " + N + " Hz");
    private static final Pattern STEADY = Pattern.compile("perf: steady ([0-9]{1,9}) pictures");
    private static final Pattern SYNC = Pattern.compile("perf: sync \\| matched " + N + " Hz \\| prepared "
            + COUNT + " \\| consecutive skips " + COUNT + "$");
    private static final Pattern TIMING = Pattern.compile("perf: timing \\| gaps " + COUNT
            + " over (25|50) ms worst " + N + " ms \\| swap max " + N + " ms \\| shader max " + N
            + " ms \\| learned " + COUNT + " fallback draws " + COUNT + "$");
    private static final Pattern OUTPUT = Pattern.compile("perf: output " + N + " fps \\| middle " + N
            + " fps \\| drops " + COUNT + " behind " + COUNT + " cuts " + COUNT
            + " \\| GPU pending " + COUNT + " of " + COUNT + " peak " + COUNT + " errors " + COUNT + "$");
    private static final Pattern FRAME = Pattern.compile("perf: " + N + " fps \\(\\d+ in " + N
            + "s\\) links " + N + " \\| per frame: draws " + N + " render " + N + " present " + N
            + " readback " + N + " queue " + N + " idle " + N + " ms \\| CPU app " + N + "% render " + N + "%");
    private static final Pattern MULTI = Pattern.compile("perf: multi-piece \\| legacy " + COUNT
            + " actual " + COUNT + " restart groups " + COUNT + " individual " + COUNT);
    private long legacyCalls, actualCalls, restartGroups;
    private static final Pattern STAGES = Pattern.compile("perf: renderer per frame ms \\| shaders " + N
            + " state " + N + " uniforms " + N + " textures " + N + " vertices " + N + " draw " + N
            + " copy " + N + " upload " + N + " \\| batches " + N + " pieces in " + N + " calls");
    private static final Pattern STREAMS = Pattern.compile("perf: streams \\w+ \\| writes per frame direct " + N
            + " range " + N + " staged " + N + " \\| " + N + " MiB transfer " + N
            + " ms \\| uniform binds " + N + " in " + N + " ms");
    private static final int FPS = 0, SECONDS = 1, LINKS = 2, DRAWS = 3, RENDER = 4, PRESENT = 5,
            READBACK = 6, QUEUE = 7, IDLE = 8, APP_CPU = 9, RENDER_CPU = 10, SHADERS = 11,
            STATE = 12, UNIFORMS = 13, TEXTURES = 14, VERTICES = 15, DRAW = 16, COPY = 17,
            UPLOAD = 18, PIECES = 19, CALLS = 20, DIRECT = 21, RANGE = 22, STAGED = 23,
            MIB = 24, TRANSFER_MS = 25, BINDS = 26, BIND_MS = 27, OUTPUT_FPS = 28, MIDDLE_FPS = 29,
            DROPS = 30, BEHIND = 31, CUTS = 32, PENDING = 33, POLLS = 34, PEAK = 35, ERRORS = 36,
            GAPS = 37, THRESHOLD = 38, WORST = 39, SWAP_MAX = 40, SHADER_MAX = 41, LEARNED = 42, FALLBACK = 43,
            INTERVALS = 44, SHORT = 45, LATE = 46, MEAN_ERROR = 47, QUEUE_PEAK = 48, TARGET = 49, SCHEDULED = 50,
            DISPLAY_N = 51, DISPLAY_SHORT = 52, DISPLAY_LATE = 53, DISPLAY_GAPS = 54, DISPLAY_WORST = 55,
            DISPLAY_ERROR = 56, UNAVAILABLE = 57, REFRESH = 58, THREAD_DROPS = 59;
    private static final int RECENT = 20, WINDOW = 5;
    private final List<double[]> recent = new ArrayList<>(), window = new ArrayList<>(), busiest = new ArrayList<>();
    private double busiestDraws;
    private double[] current, longestGap, longestScreenGap;
    private String screenDetail = "", latestSync = "";
    private boolean sampled;
    private String pairMode = "", priority = "";
    private long early, pressure, pendingFences, fences;
    private long alignedFrames, peakCushion;
    private double requestedHz;
    private long validMid, invalidMid, invalidRun, spaced, recovered, steadyFrames;
    private boolean direct, mapped, staged, noCoherent, requested, disabled;
    private String cpu = "CPU mode unavailable", graphics = "", strips = "", rejected = "";
    private final TextureStatus textures = new TextureStatus();

    // A pack can import successfully without containing a match for the scene played.
    private static final class TextureStatus {
        private boolean opened, drawn, failed;

        void accept(String line) {
            if (!line.startsWith("hd textures: ")) return;
            opened = true;
            if (line.equals("hd textures: first replacement drawn")) drawn = true;
            if (line.startsWith("hd textures: upload failed") ||
                    line.endsWith("is not a DDS picture the port can read")) failed = true;
        }

        String summary() {
            if (!opened) return "";
            return "\nHD textures · " + (drawn ? "In use" : "No replacements drawn")
                    + (failed ? " · Some textures failed to load" : "");
        }
    }
    private String shaderSetup = "", shaderWorker = "", pacing = "", motion = "", poses = "";
    private String shadows = "", shadowDetail = "", refinements = "", scenery = "", placement = "";
    private final AudioStatus audio = new AudioStatus();

    // These rows describe the whole session, independent of the sampled render windows.
    // Only retain complete, known fields. Other audio logs may include a device name.
    private static final class AudioStatus {
        private static final Pattern OUTPUT = Pattern.compile("audio: output (Balanced|Compatibility|Original)"
                + " (AAudio|openslES) " + COUNT + " Hz " + COUNT + " frames");
        private static final Pattern HEALTH = Pattern.compile("audio: health queue " + COUNT
                + " ms underruns " + COUNT + " dropped " + COUNT);
        private static final String DISCONNECT = "ERROR: aaudio: Audio device triggered error -899 (AAUDIO_ERROR_DISCONNECTED)";
        private Matcher output, health;
        private long disconnects;

        void accept(String line) {
            if (line.startsWith("audio: output ")) {
                Matcher m = OUTPUT.matcher(line);
                if (m.matches()) output = m;
            } else if (line.startsWith("audio: health ")) {
                Matcher m = HEALTH.matcher(line);
                if (m.matches()) health = m;  // Already cumulative, never sum snapshots.
            } else if (line.equals(DISCONNECT)) {
                ++disconnects;
            }
        }

        void appendHeader(StringBuilder header) {
            if (output != null) header.append(output.group()).append('\n');
            if (health != null) header.append(health.group()).append('\n');
            if (disconnects > 0) header.append("audio: AAudio disconnects ").append(disconnects).append('\n');
        }

        String summary() {
            String text = "";
            if (output != null) text += "\nAudio · " + output.group(1) + " · " + output.group(2)
                    + " · " + output.group(3) + " Hz · " + output.group(4) + " frames";
            if (health != null) text += "\nAudio queue · " + health.group(1) + " ms · Underruns "
                    + health.group(2) + " · Dropped blocks " + health.group(3);
            if (disconnects > 0) text += "\nAAudio disconnects · " + disconnects;
            return text;
        }
    }

    static String read(File file) throws IOException {
        PerformanceReport report = new PerformanceReport();
        try (BufferedReader in = new BufferedReader(new InputStreamReader(
                new FileInputStream(file), StandardCharsets.UTF_8), 65536)) {
            for (String line; (line = in.readLine()) != null; ) report.accept(line);
        }
        return report.summary();
    }

    /** Same last valid pacing status as the report, even after a long session. */
    static String logExcerpt(File file) throws IOException {
        final int limit = 24 * 1024;
        StringBuilder header = new StringBuilder();
        if (file.length() > limit) {
            AudioStatus audio = new AudioStatus();
            TextureStatus textures = new TextureStatus();
            String latest = "", promotions = "";
            try (BufferedReader in = new BufferedReader(new InputStreamReader(
                    new FileInputStream(file), StandardCharsets.UTF_8), 65536)) {
                for (String line; (line = in.readLine()) != null; ) {
                    audio.accept(line);
                    textures.accept(line);
                    if (line.startsWith("pacing: ") && PACING.matcher(line).matches()) latest = line;
                    else if (line.startsWith("shaders: background totals ") && PROMOTED.matcher(line).matches()) promotions = line;
                    else if (header.length() + line.length() < 1400 && (line.startsWith("Android 0.")
                            || line.startsWith("graphics: ") || line.startsWith("shaders: ")
                            || line.startsWith("ES rings:") || line.startsWith("ES unpack:") || line.startsWith("ES strips:")))
                        header.append(line).append('\n');
                }
            }
            audio.appendHeader(header);
            if (textures.opened) header.append(textures.summary()).append('\n');
            if (!promotions.isEmpty()) header.append(promotions).append('\n');
            if (!latest.isEmpty()) header.append(latest).append('\n');
            header.append("[Last 24 KiB]\n");
        }
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            long length = input.length();
            byte[] tail = new byte[(int)Math.min(length, limit)];
            input.seek(length - tail.length);
            input.readFully(tail);
            int start = 0;
            while (start < tail.length && (tail[start] & 0xc0) == 0x80) ++start;
            return header.append(new String(tail, start, tail.length - start, StandardCharsets.UTF_8)).toString();
        }
    }

    private void accept(String line) {
        audio.accept(line);
        textures.accept(line);
        if (line.startsWith("Android ")) {
            Matcher header = HEADER.matcher(line);
            if (header.find()) {
                cpu = "TLS " + header.group(1) + " · " + header.group(2);
                sampled = "0.14".equals(header.group(1)) || "0.15".equals(header.group(1))
                        || "0.16".equals(header.group(1)) || "0.17".equals(header.group(1)) || "0.18".equals(header.group(1)) || "0.19".equals(header.group(1)) || "0.20".equals(header.group(1)) || "0.21".equals(header.group(1)) || "0.22".equals(header.group(1)) || "0.23".equals(header.group(1)) || "0.27".equals(header.group(1)) || "0.28".equals(header.group(1)) || "0.29".equals(header.group(1)) || "0.30".equals(header.group(1)) || "0.31".equals(header.group(1)) || "0.32".equals(header.group(1)) || "0.33".equals(header.group(1)) || "0.34".equals(header.group(1)) || "0.35".equals(header.group(1)) || "0.36".equals(header.group(1)) || "0.37".equals(header.group(1)) || "0.38".equals(header.group(1)) || "0.39".equals(header.group(1)) || "0.40".equals(header.group(1)) || "0.41".equals(header.group(1)) || "0.42".equals(header.group(1)) || "0.43".equals(header.group(1)) || "0.44".equals(header.group(1))
                        || "0.45".equals(header.group(1)) || "0.46".equals(header.group(1)) || "0.47".equals(header.group(1))
                        || "0.48".equals(header.group(1)) || "0.49".equals(header.group(1))
                        || "0.49.1".equals(header.group(1)) || "0.49.2".equals(header.group(1))
                        || "0.49.3".equals(header.group(1)) || "0.5".equals(header.group(1))
                        || "0.5.1".equals(header.group(1)) || "0.5.2".equals(header.group(1));
                requested = "requested".equals(header.group(3));
                disabled = "off".equals(header.group(3));
                if (line.contains("batching off")) strips = "Batching disabled";
            }
        } else if (line.startsWith("graphics: ")) {
            Matcher options = GRAPHICS.matcher(line);
            if (options.matches()) graphics = options.group(1).replaceAll(" 1(?=,|$)", " on")
                    .replaceAll(" 0(?=,|$)", " off");
            return;
        } else if (line.startsWith("shaders: ")) {
            Matcher totals = PROMOTED.matcher(line);
            if (totals.matches())
                shaderWorker = "Background shaders · " + totals.group(1) + " ready in play, " + totals.group(2) + " failed";
            else if (line.equals("shaders: background linking active"))
                shaderWorker = "Background shaders · Active";
            else if (line.startsWith("shaders: background linking unavailable"))
                shaderWorker = "Background shaders · Unavailable";
            Matcher setup = PREPARE.matcher(line);
            if (setup.matches()) shaderSetup = setup.group(5) + " · " + setup.group(1) + " ready, "
                    + setup.group(2) + " linked, " + setup.group(3) + " warmed in " + setup.group(4) + " ms";
            return;
        } else if (line.startsWith("poses: ")) {
            Matcher m = POSES.matcher(line);
            if (m.matches()) poses = "Poses · " + m.group(1) + " checked, " + m.group(2)
                    + " jumps · Rows · " + m.group(3) + " blended, " + m.group(4)
                    + " linear fallbacks, " + m.group(5) + " root only";
            return;
        } else if (line.startsWith("shadows: ")) {
            Matcher m = SHADOWS.matcher(line);
            if (m.matches()) shadows = "Shadows · " + m.group(1) + " offscreen draws, " + m.group(2)
                    + " with model tags, " + m.group(3) + " paired, " + m.group(4) + " blended";
            return;
        } else if (line.startsWith("shadow detail: ")) {
            if (SHADOW_DETAIL.matcher(line).matches())
                shadowDetail = "Shadow detail · " + line.substring("shadow detail: ".length());
            return;
        } else if (line.startsWith("smooth49: ")) {
            // Renderer counters are cumulative. Keep only the latest complete snapshot.
            if (REFINEMENTS.matcher(line).matches())
                refinements = "Refinements · " + line.substring("smooth49: ".length());
            return;
        } else if (line.startsWith("placement: ")) {
            Matcher m = PLACEMENT.matcher(line);
            if (m.matches()) placement = "Placement · " + m.group(1) + " rigid loads, " + m.group(2)
                    + " stationary draws protected";
            return;
        } else if (line.startsWith("scenery: ")) {
            Matcher m = SCENERY.matcher(line);
            if (m.matches()) scenery = "Scenery · " + m.group(1) + " fixed centres, " + m.group(2)
                    + " arrivals, " + m.group(3) + " rejected jumps";
            return;
        } else if (line.startsWith("motion: ")) {
            Matcher m = MOTION.matcher(line);
            if (m.matches()) motion = "Matrix pairs · " + m.group(1) + " checked, " + m.group(2)
                    + " anchored, " + m.group(3) + " recovered, " + m.group(4) + " snapped";
            return;
        } else if (line.startsWith("pacing: ")) {
            Matcher mode = PACING.matcher(line);
            if (mode.matches()) {
                pacing = mode.group(1);
                latestSync = "";
            }
            return;
        } else if (line.startsWith("ES rings:")) {
            // Capability detection alone doesn't tell us whether actual allocation worked.
            if (line.startsWith("ES rings: using staging")) noCoherent = true;
            else if (line.contains("using staging")) staged = true;
            else if (line.startsWith("ES rings: mapped fallback")) mapped = true;
            else if (line.startsWith("ES rings: coherent mapping")) direct = true;
            if (line.contains("rejected (")) {
                Matcher error = Pattern.compile("rejected \\(([0-9a-fA-F]{1,8})\\)").matcher(line);
                if (error.find()) rejected = "  ·  GL 0x" + error.group(1);
            }
        } else if (line.startsWith("ES strips:")) {
            if (line.contains("primitive restart")) strips = "Primitive restart";
            else if (line.contains("individual calls")) strips = "Individual strip calls";
            else if (line.contains("EXT multi-draw")) strips = "Multi-draw strips";
        }

        if (line.startsWith("perf: multi-piece ")) {
            Matcher counts = MULTI.matcher(line);
            if (counts.matches()) {
                long legacy = Long.parseLong(counts.group(1)), actual = Long.parseLong(counts.group(2));
                if (actual > 0 && legacy >= actual) {
                    legacyCalls += legacy;
                    actualCalls += actual;
                    restartGroups += Long.parseLong(counts.group(3));
                }
            }
            return;
        }
        if (!line.contains("perf: ")) return;
        // Other threads can interleave messages between the base and detailed lines.
        if (line.contains(" fps (")) {
            current = null;
            Matcher frame = FRAME.matcher(line);
            if (!frame.find()) {
                window.clear();
                return;
            }
            double[] sample = new double[THREAD_DROPS + 1];
            Arrays.fill(sample, Double.NaN);
            for (int i = 0; i < frame.groupCount(); ++i) sample[i] = Double.parseDouble(frame.group(i + 1));
            if (sample[FPS] == 0 || sample[DRAWS] == 0 || sample[SECONDS] <= 0 || sample[SECONDS] > 4) {
                window.clear();
                return;
            }
            current = sample;
            recent.add(sample);
            if (recent.size() > RECENT) recent.remove(0);
            window.add(sample);
            if (window.size() > WINDOW) window.remove(0);
            if (window.size() == WINDOW) {
                double draws = median(window, DRAWS);
                if (draws >= busiestDraws) {
                    busiestDraws = draws;
                    busiest.clear();
                    busiest.addAll(window);
                }
            }
        } else if (current != null && line.contains("perf: cadence ")) {
            Matcher cadence = CADENCE.matcher(line);
            if (cadence.find()) {
                for (int i = 0; i < cadence.groupCount(); ++i)
                    current[INTERVALS + i] = Double.parseDouble(cadence.group(i + 1));
                if (current[TARGET] <= 0 || current[SHORT] + current[LATE] > current[INTERVALS])
                    Arrays.fill(current, INTERVALS, SCHEDULED + 1, Double.NaN);
            }
        } else if (current != null && line.contains("perf: display ")) {
            Matcher display = DISPLAY.matcher(line);
            if (display.find()) {
                for (int i = 0; i < display.groupCount(); ++i)
                    current[DISPLAY_N + i] = Double.parseDouble(display.group(i + 1));
                if (current[DISPLAY_SHORT] + current[DISPLAY_LATE] > current[DISPLAY_N]
                        || current[DISPLAY_GAPS] > current[DISPLAY_N])
                    Arrays.fill(current, DISPLAY_N, THREAD_DROPS + 1, Double.NaN);
                if (current[DISPLAY_GAPS] > 0 && current[DISPLAY_WORST] >= 25 &&
                        (longestScreenGap == null || current[DISPLAY_WORST] > longestScreenGap[DISPLAY_WORST])) {
                    longestScreenGap = current;
                    screenDetail = "";
                }
            }
        } else if (current != null && current == longestScreenGap && line.contains("perf: hitch ")) {
            // The display timestamps arrive several swaps later. Only attach
            // the matching picture, never the app's independent swap maximum.
            Matcher hitch = HITCH.matcher(line);
            if (hitch.find() && Double.parseDouble(hitch.group(1)) == current[DISPLAY_WORST]) {
                screenDetail = " · " + ("middle".equals(hitch.group(2)) ? "interpolated" : "real")
                        + "\nQueue " + hitch.group(3) + " · Age " + hitch.group(4) + " ms · Late " + hitch.group(5)
                        + " ms\nSwap " + hitch.group(6) + " ms · Prior swap " + hitch.group(7) + " ms";
                StringJoiner leads = new StringJoiner(" · ");
                if (!hitch.group(8).startsWith("-")) leads.add("GPU lead " + hitch.group(8) + " ms");
                if (!hitch.group(9).startsWith("-")) leads.add("Latch lead " + hitch.group(9) + " ms");
                if (leads.length() > 0) screenDetail += "\n" + leads;
            }
        } else if (line.contains("perf: overlap ")) {
            Matcher m = OVERLAP.matcher(line);
            if (m.find()) {
                priority = m.group(1);
                early += Long.parseLong(m.group(2));
                pressure += Long.parseLong(m.group(3));
                pendingFences += Long.parseLong(m.group(4));
                fences += Long.parseLong(m.group(5));
            }
        } else if (line.contains("perf: pairs ")) {
            Matcher pairs = PAIRS.matcher(line);
            if (pairs.find()) {
                pairMode = pairs.group(1);
                spaced += Long.parseLong(pairs.group(2));
                recovered += Long.parseLong(pairs.group(3));
                validMid += Long.parseLong(pairs.group(4));
                invalidMid += Long.parseLong(pairs.group(5));
                invalidRun = Math.max(invalidRun, Long.parseLong(pairs.group(6)));
            }
        } else if (line.contains("perf: aligned ")) {
            Matcher item = ALIGNED.matcher(line);
            if (item.find()) {
                alignedFrames += Long.parseLong(item.group(1));
                peakCushion = Math.max(peakCushion, Long.parseLong(item.group(2)));
            }
        } else if (line.contains("perf: surface request ")) {
            Matcher item = VOTE.matcher(line);
            if (item.find()) requestedHz = Math.max(requestedHz, Double.parseDouble(item.group(1)));
        } else if (line.contains("perf: steady ")) {
            Matcher count = STEADY.matcher(line);
            if (count.find()) steadyFrames += Long.parseLong(count.group(1));
        } else if (current != null && line.contains("perf: sync ")) {
            Matcher sync = SYNC.matcher(line);
            if (sync.find()) {
                double hz = Double.parseDouble(sync.group(1));
                if (hz == 0) latestSync = "Independent NTSC";
                else if (hz >= 59 && hz <= 61) latestSync = String.format(Locale.US, "Matched %.3f Hz", hz);
            }
        } else if (current != null && line.contains("perf: timing ")) {
            Matcher timing = TIMING.matcher(line);
            if (timing.find()) {
                for (int i = 0; i < timing.groupCount(); ++i)
                    current[GAPS + i] = Double.parseDouble(timing.group(i + 1));
                // Retain a single outlier even when the user keeps playing
                // well past it. Link counts and maxima cover this sample.
                if (current[GAPS] > 0 && (longestGap == null || current[WORST] > longestGap[WORST]))
                    longestGap = current;
            }
        } else if (current != null && line.contains("perf: output ")) {
            Matcher output = OUTPUT.matcher(line);
            if (output.find())
                for (int i = 0; i < output.groupCount(); ++i)
                    current[OUTPUT_FPS + i] = Double.parseDouble(output.group(i + 1));
        } else if (current != null && line.contains("perf: renderer")) {
            Matcher stages = STAGES.matcher(line);
            if (stages.find())
                for (int i = 0; i < stages.groupCount(); ++i)
                    current[SHADERS + i] = Double.parseDouble(stages.group(i + 1));
        } else if (current != null && line.contains("perf: streams ")) {
            Matcher streams = STREAMS.matcher(line);
            if (streams.find())
                for (int i = 0; i < streams.groupCount(); ++i)
                    current[DIRECT + i] = Double.parseDouble(streams.group(i + 1));
        }
    }

    private static double median(List<double[]> samples, int field) {
        double[] values = new double[samples.size()];
        int n = 0;
        for (double[] sample : samples)
            if (!Double.isNaN(sample[field])) values[n++] = sample[field];
        if (n == 0) return Double.NaN;
        Arrays.sort(values, 0, n);
        return (values[n / 2] + values[(n - 1) / 2]) / 2;
    }

    private String uploads() {
        List<String> paths = new ArrayList<>();
        if (direct) paths.add("direct (coherent)");
        if (mapped) paths.add("mapped fallback");
        if (staged || (noCoherent && !mapped)) paths.add("staging fallback");
        if (!paths.isEmpty()) return String.join(" + ", paths) + rejected;
        if (!rejected.isEmpty()) return "direct rejected, fallback unconfirmed" + rejected;
        if (disabled) return "staging (direct off)";
        return requested ? "direct requested, unconfirmed" : "unavailable";
    }

    private static String coverage(int count, int size) {
        return count == size ? "" : " (" + count + "/" + size + " samples)";
    }

    private static String outputStats(List<double[]> samples, double[] m) {
        // Counts are interval totals. Keep absent rows out of the denominator,
        // especially if the log ended partway through the last sample.
        long drops = 0, behind = 0, cuts = 0, pending = 0, polls = 0, peak = 0, errors = 0;
        int count = 0;
        for (double[] sample : samples) {
            if (Double.isNaN(sample[OUTPUT_FPS])) continue;
            ++count;
            drops += (long)sample[DROPS];
            behind += (long)sample[BEHIND];
            cuts += (long)sample[CUTS];
            pending += (long)sample[PENDING];
            polls += (long)sample[POLLS];
            peak = Math.max(peak, (long)sample[PEAK]);
            errors += (long)sample[ERRORS];
        }
        return String.format(Locale.US, " · Output %.1f FPS · Interpolated %.1f FPS%s\n",
                m[OUTPUT_FPS], m[MIDDLE_FPS], coverage(count, samples.size()))
                + "Totals · Drops " + drops + " · Behind " + behind + " · Cuts " + cuts + "\n"
                + "GPU pending " + (polls == 0 ? "unavailable" : pending + "/" + polls + " checks · Peak " + peak)
                + " · Errors " + errors + "\n";
    }

    private static String timingStats(List<double[]> samples) {
        // Never combine gap counts measured against different frame budgets.
        Map<Integer, Long> gaps = new TreeMap<>();
        int count = 0;
        long learned = 0, fallback = 0;
        double worst = 0, swap = 0, shader = 0;
        for (double[] sample : samples) {
            if (Double.isNaN(sample[GAPS])) continue;
            ++count;
            gaps.merge((int)sample[THRESHOLD], (long)sample[GAPS], Long::sum);
            worst = Math.max(worst, sample[WORST]);
            swap = Math.max(swap, sample[SWAP_MAX]);
            shader = Math.max(shader, sample[SHADER_MAX]);
            learned += (long)sample[LEARNED];
            fallback += (long)sample[FALLBACK];
        }
        if (count == 0) return "";
        StringJoiner totals = new StringJoiner(", ");
        gaps.forEach((ms, n) -> totals.add(n + " over " + ms + " ms"));
        return String.format(Locale.US, "Gaps %s · Longest %.1f ms%s\nMax swap %.1f ms · Max shader lookup %.1f ms\n"
                + "Shaders learned %d · Fallback draws %d\n",
                totals, worst, coverage(count, samples.size()), swap, shader, learned, fallback);
    }

    private static String cadenceStats(List<double[]> samples) {
        long intervals = 0, early = 0, late = 0, peak = 0, scheduled = 0;
        int count = 0;
        double error = 0, target = 0;
        for (double[] s : samples) {
            if (Double.isNaN(s[INTERVALS])) continue;
            ++count;
            peak = Math.max(peak, (long)s[QUEUE_PEAK]);
            scheduled += (long)s[SCHEDULED];
            if (s[INTERVALS] == 0) continue;  // First swap has no preceding interval.
            intervals += (long)s[INTERVALS];
            early += (long)s[SHORT];
            late += (long)s[LATE];
            error += s[MEAN_ERROR] * s[INTERVALS];
            if (target == 0) target = s[TARGET];
            else if (target != s[TARGET]) target = -1;
        }
        if (count == 0) return "";
        String totals = "Peak queue " + peak + " · Scheduled " + scheduled + coverage(count, samples.size()) + "\n";
        if (intervals == 0) return "No swap intervals · " + totals;
        String goal = target < 0 ? "Mixed targets" : String.format(Locale.US, "Target %.2f ms", target);
        return String.format(Locale.US, "App swaps · Uneven %.1f%% · %d short, %d late in %d intervals\n%s · Mean error %.2f ms\n",
                100.0 * (early + late) / intervals, early, late, intervals, goal, error / intervals) + totals;
    }

    private static String displayStats(List<double[]> samples) {
        // Display timestamps arrive asynchronously. Only measured intervals
        // contribute to the mean, even when every swap was scheduled.
        long intervals = 0, early = 0, late = 0, gaps = 0, missing = 0, drops = 0;
        int count = 0;
        double error = 0, worst = 0, refresh = 0;
        for (double[] s : samples) {
            if (Double.isNaN(s[DISPLAY_N])) continue;
            ++count;
            missing += (long)s[UNAVAILABLE];
            drops += (long)s[THREAD_DROPS];
            if (count == 1) refresh = s[REFRESH];
            else if (refresh != s[REFRESH]) refresh = -1;
            if (s[DISPLAY_N] == 0) continue;
            intervals += (long)s[DISPLAY_N];
            early += (long)s[DISPLAY_SHORT];
            late += (long)s[DISPLAY_LATE];
            gaps += (long)s[DISPLAY_GAPS];
            worst = Math.max(worst, s[DISPLAY_WORST]);
            error += s[DISPLAY_ERROR] * s[DISPLAY_N];
        }
        if (count == 0) return "";
        String clock = refresh < 0 ? "Mixed refresh" : refresh == 0 ? "Timer" : String.format(Locale.US, "%.2f Hz", refresh);
        String totals = clock + " · Missing timestamps " + missing + " · Thread drops " + drops + coverage(count, samples.size()) + "\n";
        if (intervals == 0) return "Display timing unavailable\n" + totals;
        return String.format(Locale.US, "Display · Uneven %.1f%% · %d short, %d late in %d intervals\n"
                + "Gaps %d over 25 ms · Worst %.2f ms · Mean error %.2f ms\n",
                100.0 * (early + late) / intervals, early, late, intervals, gaps, worst, error / intervals) + totals;
    }

    private String stats(List<double[]> samples, boolean includeWrites, boolean compact) {
        double[] m = new double[MIDDLE_FPS + 1];
        for (int i = 0; i < m.length; ++i) m[i] = median(samples, i);
        String text = String.format(Locale.US, "Game %.1f FPS", m[FPS]);
        String cadence = cadenceStats(samples), timing = timingStats(samples), display = displayStats(samples);
        if (!Double.isNaN(m[OUTPUT_FPS])) text += outputStats(samples, m);
        else text += cadence.isEmpty() && timing.isEmpty() && display.isEmpty() ? " · " : "\n";
        text += display + cadence + timing;
        if ((!cadence.isEmpty() || !display.isEmpty()) && !includeWrites)
            return text + String.format(Locale.US, "%.0f draws/frame · %.1f ms render · %.1f ms present",
                    m[DRAWS], m[RENDER], m[PRESENT]);
        text += String.format(Locale.US,
                "%.0f draws/frame · %.1f ms render\n"
              + "Present %.1f · Readback %.1f · Queue %.1f · Idle %.1f ms\n"
              + "CPU app %.0f%% · Render thread %.0f%% · %.0f shader links/sample",
                m[DRAWS], m[RENDER], m[PRESENT], m[READBACK], m[QUEUE], m[IDLE],
                m[APP_CPU], m[RENDER_CPU], m[LINKS]);
        if (compact && !display.isEmpty()) return text;
        if (!Double.isNaN(m[SHADERS])) {
            text += String.format(Locale.US,
                    "\nStages in ms/frame%s\nShaders %.1f · State %.1f · Uniforms %.1f · Textures %.1f\n"
                  + "Vertices %.1f · Draw %.1f · Copy %.1f · Upload %.1f\n"
                  + "%.0f pieces in %.0f calls/frame",
                    sampled ? " · Draw stages sampled 1 in 8" : "",
                    m[SHADERS], m[STATE], m[UNIFORMS], m[TEXTURES], m[VERTICES], m[DRAW],
                    m[COPY], m[UPLOAD], m[PIECES], m[CALLS]);
        }
        if (includeWrites && !Double.isNaN(m[DIRECT])) {
            text += String.format(Locale.US,
                    "\nWrites/frame · Direct %.0f · Range %.0f · Staged %.0f\n"
                  + "%.2f MiB written · Fallback uploads %.2f ms · %.0f uniform binds in %.2f ms",
                    m[DIRECT], m[RANGE], m[STAGED], m[MIB], m[TRANSFER_MS], m[BINDS], m[BIND_MS]);
        }
        return text;
    }

    private String summary() {
        String text = cpu + (graphics.isEmpty() ? "" : "\nGraphics · " + graphics)
                + textures.summary()
                + (shaderSetup.isEmpty() ? "" : "\nShaders · " + shaderSetup)
                + (shaderWorker.isEmpty() ? "" : "\n" + shaderWorker)
                + (motion.isEmpty() ? "" : "\n" + motion)
                + (poses.isEmpty() ? "" : "\n" + poses)
                + (shadows.isEmpty() ? "" : "\n" + shadows)
                + (shadowDetail.isEmpty() ? "" : "\n" + shadowDetail)
                + (refinements.isEmpty() ? "" : "\n" + refinements)
                + (placement.isEmpty() ? "" : "\n" + placement)
                + (scenery.isEmpty() ? "" : "\n" + scenery)
                + (pacing.isEmpty() ? "" : "\nPacing · " + pacing)
                + (latestSync.isEmpty() ? "" : (pacing.isEmpty() ? "\n" : " · ") + latestSync)
                + audio.summary()
                + "\nUploads · " + uploads() + (strips.isEmpty() ? "" : "\n" + strips);
        if (legacyCalls > 0) {
            text += String.format(Locale.US, "\nMulti-piece draws · %,d issued / %,d estimated without restart"
                    + "\n%.1f%% fewer calls · %,d restart groups",
                    actualCalls, legacyCalls, 100.0 * (legacyCalls - actualCalls) / legacyCalls, restartGroups);
        }
        if (!pairMode.isEmpty()) {
            if (steadyFrames > 0) text += "\nDrift compensation · " + steadyFrames + " pictures";
            if (alignedFrames > 0 || peakCushion > 0)
                text += String.format(Locale.US, "\nDisplay targets · %d aligned · Peak buffer %.2f ms",
                        alignedFrames, peakCushion / 1000.0);
            if (requestedHz >= 119)
                text += String.format(Locale.US, "\nSurface request · %.2f Hz", requestedHz);
            text += "\nFrame spacing · " + pairMode + " · " + spaced + " adjusted · " + recovered + " recoveries";
            if (validMid + invalidMid > 0)
                text += "\nInterpolated timestamps · " + invalidMid + " invalid of " + (validMid + invalidMid)
                        + " · Longest run " + invalidRun;
        }
        if (!priority.isEmpty()) {
            if ("0.17".equals(pairMode) || "0.18".equals(pairMode) || "0.19".equals(pairMode) || "0.21".equals(pairMode))
                text += "\nGPU · " + priority + " priority · " + early + " early submissions · " + pressure + " replays skipped";
            if (fences > 0)
                text += "\nFrames awaiting GPU at dequeue · " + pendingFences + " of " + fences;
        }
        if (recent.isEmpty()) return text + "\n\nNo active frames recorded. Play for a few seconds and quit to the launcher.";
        if (longestScreenGap != null) {
            text += String.format(Locale.US, "\n\nLongest screen gap · %.2f ms", longestScreenGap[DISPLAY_WORST])
                    + screenDetail;
        }
        if (longestGap != null) {
            text += String.format(Locale.US, "\n\nLongest active gap · %.1f ms between swaps\nIn that %.2f s sample · %.0f links · "
                    + "Max shader lookup %.1f ms · Max swap %.1f ms",
                    longestGap[WORST], longestGap[SECONDS], longestGap[LINKS],
                    longestGap[SHADER_MAX], longestGap[SWAP_MAX]);
        }
        boolean showBusy = busiestDraws > median(recent, DRAWS) * 1.15;
        text += "\n\nRecent activity · " + recent.size() + (recent.size() == 1 ? " sample" : " samples")
                + "\n" + stats(recent, true, showBusy);
        if (showBusy) {
            // Keep the extra window compact when we already have upload details and timing peaks.
            boolean includeWrites = Double.isNaN(median(recent, DIRECT)) || Double.isNaN(median(busiest, GAPS));
            text += "\n\nMost draws per frame · " + WINDOW + " consecutive samples\n" + stats(busiest, includeWrites, true);
        }
        if (!Double.isNaN(median(recent, DISPLAY_N)) || (showBusy && !Double.isNaN(median(busiest, DISPLAY_N)))) {
            // Prioritise the picture and both activity windows on compact screens.
            String note = "\n\nDisplay uses screen timestamps. Output counts completed swaps. Uneven intervals miss the target by over 25%.";
            return text.length() + note.length() <= 2000 ? text + note : text;
        }
        text += "\n\nMedians include all passes per game frame.";
        if (!Double.isNaN(median(recent, INTERVALS)) || (showBusy && !Double.isNaN(median(busiest, INTERVALS))))
            text += " Uneven swaps differ from target by over 25%. Scheduled counts EGL requests.";
        if (!Double.isNaN(median(recent, OUTPUT_FPS)) || (showBusy && !Double.isNaN(median(busiest, OUTPUT_FPS))))
            text += " GPU pending checks prior GPU work.";
        if (!Double.isNaN(median(recent, GAPS)) || (showBusy && !Double.isNaN(median(busiest, GAPS))))
            text += " Gaps separate completed swaps of new images." +
                    (shaderWorker.isEmpty() ? " Learned shaders use fallback until next launch." : " New shaders can use fallback while compiling.");
        return text;
    }
}

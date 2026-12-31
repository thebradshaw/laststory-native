package org.laststory.nativeport;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import java.util.Locale;

/** Scores a completed, private benchmark capture off the UI thread. */
final class BenchmarkScore {
    private static final int HEADER = 128, CAPACITY = 16384, STRIDE = 256;
    private static final int MIDDLE = 1, EVICTED = 2, SWAPPED = 4, INVALID = 16, FAILED = 128;
    private static final long MS = 1_000_000L, SECOND = 1_000 * MS;

    private BenchmarkScore() {}

    private static byte[] read(File file, int limit) throws IOException {
        if (!Files.isRegularFile(file.toPath(), LinkOption.NOFOLLOW_LINKS))
            throw new IOException("Missing benchmark data.");
        // The native writer owns an exclusive lock until the trace closes.
        try (FileChannel in = FileChannel.open(file.toPath(), StandardOpenOption.READ, LinkOption.NOFOLLOW_LINKS);
             FileLock lock = in.tryLock(0, Long.MAX_VALUE, true)) {
            if (lock == null) throw new IOException("Benchmark data still in use.");
            long size = in.size();
            if (size <= 0 || size > limit) throw new IOException("Unexpected benchmark data size.");
            ByteBuffer bytes = ByteBuffer.allocate((int) size);
            while (bytes.hasRemaining())
                if (in.read(bytes) <= 0) throw new IOException("Short benchmark file.");
            if (in.size() != size) throw new IOException("Benchmark data changed while reading.");
            return bytes.array();
        } catch (OverlappingFileLockException busy) {
            throw new IOException("Benchmark data still in use.", busy);
        }
    }

    static final class Result {
        final String text;
        final String issue;
        final double cost; // Equal phase weights, excess display ms/min. Incomplete = NaN.
        final String event;
        final boolean fast, moved;

        private Result(String text, String issue, double cost, Route route) {
            this.text = text;
            this.issue = issue;
            this.cost = cost;
            event = route.event;
            fast = route.held;
            moved = route.moved;
        }
    }

    private static final class Stats {
        int n, middle, holds, severe, unknown, evicted, jumps, missingReal, missingMid;
        int shortPredictions, extended, missingShort, explicitInvalid;
        long elapsed, draws, fallback, learned;
        private long[] intervals = new long[128];

        void record(long dt, boolean mid, long advance) {
            if (n == intervals.length) intervals = Arrays.copyOf(intervals, n * 2);
            intervals[n++] = dt;
            elapsed += dt;
            if (mid) ++middle;
            if (dt > 25 * MS) ++holds;
            if (dt > 42 * MS) ++severe;
            // The panel can hold a steady cadence while the motion skips
            // a midpoint. Report that separately from long display holds.
            if (advance > 1 && dt >= 12_500_000 && dt <= 20_833_333) ++jumps;
        }

        // Match gameplay_trace.py. An anomalous median should never make
        // a run at 30 FPS look as smooth as a run at 60.
        double cost() {
            if (n == 0) return Double.NaN;
            Arrays.sort(intervals, 0, n);
            double base = (intervals[(n - 1) / 2] + intervals[n / 2]) * 0.5;
            if (base < 12.5 * MS || base > SECOND / 48.0) base = SECOND / 60.0;
            double excess = 0;
            for (int i = n - holds; i < n; i++) excess += intervals[i] - base;
            return 60_000 * excess / elapsed;
        }

        String summary(double cost, long span, String issue) {
            // Coverage counts adjacent display timestamp pairs. A missing
            // timestamp can make two intervals unknown. Evictions never swap.
            String counts = n + " known · " + unknown + " unknown · " + evicted + " evicted · jumps " + jumps;
            if (draws > 0)
                counts += String.format(Locale.ROOT, "\nFallback shaders · %d/%d draws (%.1f%%) · %d new sources",
                        fallback, draws, 100.0 * fallback / draws, learned);
            if (missingReal + missingMid > 0)
                counts += "\nMissing display timestamps · " + missingReal + " real · " + missingMid + " mid";
            if (explicitInvalid > 0)
                counts += "\nEGL reported no presentation · " + explicitInvalid;
            if (shortPredictions > 0)
                counts += "\nShort 60 Hz predictions · " + shortPredictions + " · extended " + extended
                        + " · missing timestamps " + missingShort;
            if (n == 0) return "No confirmed intervals · " + counts;
            // Never round a rejected interval count up to 90.0%.
            double percent = Math.floor(1000.0 * n / (n + unknown)) / 10.0;
            String coverage = String.format(Locale.ROOT, "%.1f%% of intervals · %.2f s timed",
                    percent, (double) elapsed / SECOND);
            if (span > 0) coverage += String.format(Locale.ROOT, " · %.2f s route", (double) span / SECOND);
            // In a partial phase, keep the actual hold evidence. Do not
            // extrapolate FPS or delay/minute across missing intervals.
            if (issue != null) return String.format(Locale.ROOT,
                    "%s · FPS withheld\n%s\nWorst observed %.1f ms · >25 / >42 ms %d / %d\n%s",
                    issue, coverage, intervals[n - 1] / (double) MS, holds, severe, counts);
            double hz = (double) SECOND / elapsed;
            return String.format(Locale.ROOT,
                    "%.1f s · %.1f FPS (%.1f real + %.1f mid)%s\n" +
                    "P99 %.1f · worst %.1f ms · >25 / >42 ms %d / %d (%.2f%% / %.2f%%)\n" +
                    "%.0f ms excess/min · %s",
                    (double) elapsed / SECOND, n * hz, (n - middle) * hz, middle * hz,
                    unknown > 0 ? " · known intervals only\n" + coverage : "",
                    intervals[(n * 99 - 1) / 100] / (double) MS, intervals[n - 1] / (double) MS,
                    holds, severe, holds * 100.0 / n, severe * 100.0 / n, cost, counts);
        }
    }

    // The load immediately before the scripted scene is outside all scored
    // phases. Track the largest burst and up to six swaps starting there.
    private static final class UploadPeak {
        int kib, uploadUs, remaining, swaps;
        boolean streamed;
        long worst;

        void consider(ByteBuffer bytes, int at) {
            int packed = bytes.getInt(at + 244);
            int size = packed & Integer.MAX_VALUE;
            if (size < 4096 || size <= kib) return;
            kib = size;
            streamed = packed < 0;
            uploadUs = bytes.getShort(at + 186) & 65535;
            remaining = 6;
            swaps = 0;
            worst = 0;
        }

        void swap(long prior, long display) {
            if (remaining == 0) return;
            --remaining;
            ++swaps;
            if (prior > 0 && display > prior && display - prior <= 500 * MS)
                worst = Math.max(worst, display - prior);
        }

        String summary() {
            if (kib == 0) return "";
            return String.format(Locale.ROOT,
                    "\nPre-scene texture peak · %d KiB · %.2f ms upload · streaming %s" +
                    "\nWorst confirmed display interval across %d swaps · %s",
                    kib, uploadUs / 1000.0, streamed ? "on" : "off", swaps,
                    worst == 0 ? "unavailable" : String.format(Locale.ROOT, "%.1f ms", worst / (double) MS));
        }
    }

    private static final class Route {
        final long[] edge = {Long.MAX_VALUE, Long.MAX_VALUE, Long.MAX_VALUE, Long.MAX_VALUE};
        int reached;
        String event = "";
        boolean held, pressed, accelerated, moved;

        Route(File events) throws IOException {
            String text = new String(read(events, 64 * 1024), StandardCharsets.US_ASCII);
            long previous = -1;
            for (String line : text.split("\n")) {
                int split = line.indexOf(' ');
                if (split < 0) split = line.indexOf('\t');
                if (split < 1 || split > 19) throw new IOException("Invalid benchmark event.");
                long ns;
                try {
                    ns = Long.parseLong(line.substring(0, split));
                } catch (NumberFormatException invalid) {
                    throw new IOException("Invalid benchmark time.", invalid);
                }
                if (ns < 0 || ns < previous) throw new IOException("Benchmark event times out of order.");
                previous = ns;
                int index;
                String token = line.substring(split + 1).trim();
                switch (token) {
                    case "cutscene": index = 0; break;
                    case "fast_forward": index = 0; held = true; break;
                    case "transition": index = 1; break;
                    case "gameplay": index = 2; break;
                    case "done": index = 3; break;
                    case "a_down":
                        if (held && reached == 1) pressed = true;
                        continue;
                    case "accelerated":
                        if (pressed && reached == 1) accelerated = true;
                        continue;
                    case "motion":
                        if (reached == 3) moved = true;
                        continue;
                    default:
                        if (token.matches("event_[0-9a-f]{8}")) {
                            if (!event.isEmpty() || reached != 0) throw new IOException("Ambiguous benchmark event.");
                            event = token.substring(6);
                        }
                        continue;
                }
                if (index != reached || (index > 0 && ns <= edge[index - 1]))
                    throw new IOException("Benchmark phases out of order.");
                edge[reached++] = ns;
            }
        }

        int phase(long ns) {
            if (ns < edge[0] || ns >= edge[3]) return -1;
            if (ns < edge[1]) return 0;
            return ns < edge[2] ? 1 : 2;
        }
    }

    static String describe(File frames, File events) throws IOException {
        return evaluate(frames, events).text;
    }

    static Result evaluate(File frames, File events) throws IOException {
        Route route = new Route(events);
        byte[] data = read(frames, HEADER + STRIDE * CAPACITY);
        ByteBuffer bytes = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
        if (data.length != HEADER + STRIDE * CAPACITY ||
                !"TLSFRM15".equals(new String(data, 0, 8, StandardCharsets.US_ASCII)) ||
                bytes.getInt(8) != 2 || bytes.getInt(12) != HEADER || bytes.getInt(16) != STRIDE ||
                bytes.getInt(20) != CAPACITY || bytes.getLong(40) == 0)
            throw new IOException("Invalid benchmark capture.");
        boolean packed = bytes.get(48) == 'E' && bytes.get(49) == 'V'
                && bytes.get(50) == '2' && bytes.get(51) == '2';
        long last = bytes.getLong(24);
        if (last <= 0 || last > (1L << 60)) throw new IOException("Missing benchmark pictures.");
        boolean preset = (bytes.getInt(36) & (1024 | 15)) == 12;
        Stats[] phases = {new Stats(), new Stats(), new Stats()};
        UploadPeak peak = new UploadPeak();
        long priorDisplay = 0, priorEnqueue = 0, priorSlot = 0;
        int segment = -1;
        boolean discontinuity = false, truncated = false, failed = false;
        long first = Math.max(1, last - CAPACITY + 1);
        for (long id = first; id <= last; ++id) {
            int at = HEADER + (int) ((id - 1) % CAPACITY) * STRIDE;
            long enqueue = bytes.getLong(at + 16);
            if (bytes.getLong(at) != id || enqueue <= 0 || enqueue < priorEnqueue)
                throw new IOException("Missing or unordered benchmark pictures.");
            priorEnqueue = enqueue;
            if (id == first && id > 1 && enqueue > route.edge[0]) truncated = true;
            if (enqueue >= route.edge[3]) break;
            int phase = route.phase(enqueue);
            Stats stats = phase < 0 ? null : phases[phase];
            int flags = bytes.getInt(at + 128);
            int surface = bytes.getInt(at + 188);
            if (surface != segment) {
                if (segment != -1 && stats != null) discontinuity = true;
                segment = surface;
                priorDisplay = 0;
                peak.remaining = 0;
            }
            if (route.reached > 0 && enqueue < route.edge[0]) peak.consider(bytes, at);
            if (stats != null) {
                // Draw counters are deltas at enqueue. Include the GPU work of
                // pictures discarded before presentation, mask EV22 event bits.
                stats.draws += bytes.getInt(at + 140) & 0xffffffffL;
                stats.fallback += bytes.getInt(at + 152) & (packed ? 0xffffffL : 0xffffffffL);
                stats.learned += bytes.getInt(at + 148) & (packed ? 0xffffL : 0xffffffffL);
                if ((bytes.getShort(at + 180) & 65535) != 1920 ||
                        (bytes.getShort(at + 184) & 65535) != 1344) preset = false;
                if ((flags & FAILED) != 0) failed = true;
            }
            if ((flags & EVICTED) != 0) {
                // An eviction reached no swap. The next known scan-out can
                // still measure the complete hold of the previous picture.
                if (stats != null) ++stats.evicted;
                continue;
            }
            long display = bytes.getLong(at + 88);
            long slot = 2 * bytes.getLong(at + 8) - (flags & MIDDLE);
            if ((flags & (SWAPPED | INVALID | FAILED)) != SWAPPED || display <= 0)
                display = 0;
            if ((flags & SWAPPED) != 0) peak.swap(priorDisplay, display);
            if (stats != null) {
                // Match the 60 Hz window in display_clock.h. Count the same
                // exposure on earlier builds, including eligible baselines.
                int activity = bytes.getShort(at + 134) & 65535;
                long refresh = bytes.getLong(at + 120), latency = bytes.getLong(at + 232);
                if (Math.abs(refresh - 16_683_333L) <= 50_000L && latency > 0 && latency < 12 * MS) {
                    ++stats.shortPredictions;
                    if ((activity & 16384) != 0) ++stats.extended;
                    if (display == 0) ++stats.missingShort;
                }
                if (display == 0 && (activity & 32768) != 0) ++stats.explicitInvalid;
                // Attribute the interval to its ending picture, including
                // the long first frame when the game takes control again.
                if (display == 0) {
                    if ((flags & MIDDLE) != 0) ++stats.missingMid;
                    else ++stats.missingReal;
                }
                long dt = display - priorDisplay;
                if (priorDisplay == 0 || display == 0) {
                    ++stats.unknown;
                } else if (dt <= 0 || dt > 500 * MS) {
                    ++stats.unknown;
                    discontinuity = true;
                } else {
                    stats.record(dt, (flags & MIDDLE) != 0, slot - priorSlot);
                }
            }
            priorDisplay = display;
            priorSlot = slot;
        }
        String cinema = route.held ? "Fast-forward" : "Cutscene";
        if (route.held && !route.accelerated)
            cinema = route.pressed ? "A held · speed unverified" : "Fast-forward input unconfirmed";
        String[] labels = {cinema, "Transition", "Gameplay"};
        int[] minimum = {30, 15, 90};
        String issue = null;
        if (route.held && !route.accelerated) issue = "Fast-forward speed unverified";
        else if (route.reached < 4)
            issue = new String[]{"Cutscene not reached", "No transition", "No gameplay", "Stopped early"}[route.reached];
        else if (!preset) issue = "3× Smooth 60 unavailable";
        else if (truncated || route.edge[3] - priorEnqueue > 500 * MS) issue = "Partial trace";
        else if (phases[2].draws > 0 && phases[2].draws == phases[2].fallback)
            issue = "Only fallback shaders during gameplay";
        else if (discontinuity) issue = "Display timing interrupted";
        else if (failed) issue = "Swap failed";
        double sum = 0;
        StringBuilder details = new StringBuilder();
        for (int i = 0; i < phases.length && i < route.reached; ++i) {
            Stats stats = phases[i];
            long span = i + 1 < route.reached ? route.edge[i + 1] - route.edge[i] : 0;
            String phaseIssue = null;
            if (span == 0) phaseIssue = "phase unfinished";
            else if (stats.n < minimum[i]) phaseIssue = "sample too short";
            // Counts alone could hide a long outage. Check coverage in wall
            // time too, allowing 100 ms for queue lag at the two boundaries.
            else if (stats.unknown * 9 > stats.n) phaseIssue = "timing coverage below 90%";
            else if (stats.elapsed + 100 * MS < 0.9 * span) phaseIssue = "timing coverage below 90% of phase duration";
            if (issue == null && phaseIssue != null) issue = labels[i] + " " + phaseIssue;
            double cost = stats.cost();
            sum += cost;
            details.append('\n').append(labels[i]).append(" · ").append(stats.summary(cost, span, phaseIssue));
        }
        double score = issue == null ? sum / phases.length : Double.NaN;
        String heading = issue == null
                ? String.format(Locale.ROOT, "Eligible for comparison · 3× Smooth 60 · %.0f ms excess/min", score)
                : "Incomplete · " + issue;
        return new Result(heading + details + peak.summary(), issue, score, route);
    }
}

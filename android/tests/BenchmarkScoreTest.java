package org.laststory.nativeport;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardOpenOption;
import java.util.Arrays;
import java.util.Locale;

/** No phone or game required. The fixtures use the same format as gameplay_trace.h. */
public final class BenchmarkScoreTest {
    static final long PERIOD = 16_666_667L;
    static final int SLOTS = 16384;
    static final int COUNT = 252;
    static Path frames, events;
    static ByteBuffer bytes;
    static String route;

    static int at(int id) { return 128 + (id - 1) % SLOTS * 256; }

    static void fixture(int first) {
        bytes = ByteBuffer.allocate(128 + 256 * SLOTS).order(ByteOrder.LITTLE_ENDIAN);
        bytes.put("TLSFRM15".getBytes(StandardCharsets.US_ASCII));
        bytes.putInt(2).putInt(128).putInt(256).putInt(SLOTS).putLong(first + COUNT - 1).putInt(7).putInt(12).putLong(1);
        for (int id = Math.max(1, first + COUNT - SLOTS); id < first + COUNT; ++id) {
            int p = at(id);
            bytes.putLong(p, id).putLong(p + 8, id/2 + 1).putLong(p + 16, id * PERIOD);
            bytes.putLong(p + 88, (id + 2) * PERIOD).putInt(p + 128, 4 | (1 - (id & 1)));
            // Nonzero packed fields must not affect dimensions.
            bytes.putInt(p + 180, 1920 | (3 << 16)).putInt(p + 184, 1344 | (600 << 16));
            bytes.putInt(p + 188, 1);
        }
        route = "0 boot\n1 title\n2 event_f0001234\n" + (first + 1)*PERIOD + " cutscene\n" +
                (first + 61)*PERIOD + " transition\n" + (first + 121)*PERIOD + " gameplay\n" +
                (first + 241)*PERIOD + " done\n";
    }

    static BenchmarkScore.Result stats() throws IOException {
        Files.write(frames, bytes.array());
        Files.write(events, route.getBytes(StandardCharsets.US_ASCII));
        return BenchmarkScore.evaluate(frames.toFile(), events.toFile());
    }

    static String report() throws IOException {
        Files.write(frames, bytes.array());
        Files.write(events, route.getBytes(StandardCharsets.US_ASCII));
        return BenchmarkScore.describe(frames.toFile(), events.toFile());
    }

    static void mustThrow() throws IOException {
        try {
            report();
            throw new AssertionError("Expected malformed capture rejection");
        } catch (IOException expected) {
            // Reject incomplete binaries and ambiguous phase order.
        }
    }

    static void expect(String value, String section) {
        if (!value.contains(section)) throw new AssertionError("Missing " + section + " in " + value);
    }

    static void checkUploadPeak() throws IOException {
        fixture(12);
        // The marker is picture 13. Neither the streaming bit nor the
        // larger in-scene upload should trigger the pre-scene report.
        bytes.putInt(at(2) + 244, Integer.MIN_VALUE | 4095);
        bytes.putInt(at(13) + 244, 32000);
        if (report().contains("Pre-scene")) throw new AssertionError("False peak");
        bytes.putInt(at(3) + 244, 4096);
        expect(report(), "Pre-scene texture peak · 4096 KiB · 0.60 ms upload · streaming off");
        bytes.putInt(at(5) + 244, Integer.MIN_VALUE | 25586);
        bytes.putShort(at(5) + 186, (short) 35450);
        bytes.putInt(at(6) + 128, 2); // Evicted before swap.
        bytes.putInt(at(7) + 128, 4 | 16); // Unknown display time still consumes a swap.
        bytes.putInt(at(9) + 244, 5000);
        for (int id = 11; id < 12 + COUNT; ++id) {
            // Picture 11 is the sixth swap. Ignore the larger seventh interval.
            long extra = id == 11 ? 2 * PERIOD : 6 * PERIOD;
            bytes.putLong(at(id) + 88, (id + 2) * PERIOD + extra);
        }
        BenchmarkScore.Result peak = stats();
        expect(peak.text, "Pre-scene texture peak · 25586 KiB · 35.45 ms upload · streaming on");
        expect(peak.text, "Worst confirmed display interval across 6 swaps · 50.0 ms");
        if (peak.cost != 0) throw new AssertionError("Pre-scene work changed score");

        // The missing timestamp cannot bridge to the following display.
        // The new surface ends the observation window before the 50 ms gap.
        for (int id = 10; id < 12 + COUNT; ++id) bytes.putInt(at(id) + 188, 2);
        expect(report(), "Worst confirmed display interval across 4 swaps · 16.7 ms");
        bytes.putLong(at(5) + 88, 0);
        bytes.putLong(at(9) + 88, 0);
        expect(report(), "Worst confirmed display interval across 4 swaps · unavailable");
    }

    public static void main(String[] args) throws IOException {
        Locale.setDefault(Locale.FRANCE);
        frames = Paths.get(args[0], "frames.bin");
        events = Paths.get(args[0], "events.txt");
        checkUploadPeak();
        fixture(1);
        bytes.position(48);
        bytes.put("EV22".getBytes(StandardCharsets.US_ASCII));
        for (int id = 122; id < 242; ++id) {
            bytes.putInt(at(id)+140, 100);
            bytes.putInt(at(id)+148, 0x10200001);
            bytes.putInt(at(id)+152, 0xe3000064);
        }
        bytes.putInt(at(125)+128, 2);  // Evicted draws count as GPU work.
        BenchmarkScore.Result cold = stats();
        if (Double.isFinite(cold.cost)) throw new AssertionError("Scored generic-only gameplay");
        expect(cold.text, "Only fallback shaders during gameplay");
        expect(cold.text, "12000/12000 draws (100.0%) · 120 new sources");
        bytes.putInt(at(125)+152, 0xe3000000);
        expect(report(), "11900/12000 draws");

        fixture(1);
        String clean = report();
        expect(clean, "Eligible for comparison");
        BenchmarkScore.Result normal = stats();
        if (normal.cost != 0 || normal.fast || normal.moved || !normal.event.equals("f0001234"))
            throw new AssertionError("Normal score");
        expect(clean, "Cutscene · 1.0 s · 60.0 FPS (30.0 real + 30.0 mid)");
        expect(clean, "Gameplay · 2.0 s");
        expect(clean, "120 known · 0 unknown · 0 evicted · jumps 0");
        try (FileChannel channel = FileChannel.open(frames, StandardOpenOption.WRITE);
                FileLock lock = channel.lock()) {
            if (!lock.isValid()) throw new AssertionError("No writer lock");
            try {
                BenchmarkScore.evaluate(frames.toFile(), events.toFile());
                throw new AssertionError("Scored a live file");
            } catch (IOException expected) {
                expect(expected.getMessage(), "in use");
            }
        }
        route = route.replace(' ', '\t');
        if (!clean.equals(report())) throw new AssertionError("Tab separators");
        for (int id = 150; id <= COUNT; ++id) bytes.putLong(at(id) + 8, id/2 + 2);
        expect(report(), "120 known · 0 unknown · 0 evicted · jumps 1");
        bytes.putLong(at(154)+120, 16_666_667L).putLong(at(154)+232, 8_333_333L);
        bytes.putShort(at(154)+134, (short)(8192 | 16384 | 32768)).putLong(at(154)+88, 0L);
        bytes.putLong(at(155)+120, 8_333_333L).putLong(at(155)+232, 8_333_333L);
        expect(report(), "Short 60 Hz predictions · 1 · extended 1 · missing timestamps 1");
        expect(report(), "EGL reported no presentation · 1");
        fixture(SLOTS - 4);
        if (!clean.equals(report())) throw new AssertionError("Lost samples on ring wrap");
        route = route.replace((SLOTS-3)*PERIOD + " cutscene", "999999 cutscene");
        expect(report(), "Incomplete · Partial trace");

        fixture(1);
        // The first transition picture takes 50 ms to display. No other
        // interval changes, and the measured phase ends at the original event.
        for (int i = 62; i <= COUNT; ++i)
            bytes.putLong(at(i) + 88, bytes.getLong(at(i) + 88) + 2*PERIOD);
        String changed = report();
        expect(changed, "Transition · 1.0 s · 58.1 FPS");
        expect(changed, "P99 50.0 · worst 50.0 ms · >25 / >42 ms 1 / 1");
        expect(changed, "1935 ms excess/min");
        if (Math.abs(stats().cost - 1935.48387 / 3) > 0.01) throw new AssertionError("Unequal weights");
        expect(changed, "Gameplay · 2.0 s · 60.0 FPS");

        fixture(1);
        bytes.putLong(at(64) + 88, (63 + 2)*PERIOD + 25_000_000L);
        for (int i = 70; i <= COUNT; ++i)
            bytes.putLong(at(i) + 88, (i + 1)*PERIOD + 42_000_000L);
        expect(report(), "P99 42.0 · worst 42.0 ms · >25 / >42 ms 1 / 0");

        fixture(1);
        bytes.putInt(at(63) + 128, 4 | 16);  // Invalid display result.
        bytes.putLong(at(69) + 88, 0);      // Valid swap, unknown result.
        bytes.putInt(at(72) + 128, 2);     // No swap. Count the true hold.
        String missing = report();
        expect(missing, "P99 33.3 · worst 33.3 ms · >25 / >42 ms 1 / 0");
        expect(missing, "55 known · 4 unknown · 1 evicted");
        expect(missing, "Missing display timestamps · 2 real · 0 mid");
        expect(missing, "known intervals only");
        expect(missing, "93.2% of intervals");
        for (int id = 80; id < 97; ++id) bytes.putLong(at(id) + 88, 0);
        expect(report(), "Incomplete · Transition timing coverage below 90%");

        // Two low-coverage phases in a single pass. The valid cutscene
        // still has a rate, the other two retain only observed raw evidence.
        fixture(1);
        for (int id = 70; id <= COUNT; ++id)
            bytes.putLong(at(id) + 88, bytes.getLong(at(id) + 88) + PERIOD);
        for (int id = 80; id <= 99; ++id) bytes.putLong(at(id) + 88, 0);
        for (int id = 160; id <= 188; ++id) bytes.putLong(at(id) + 88, 0);
        BenchmarkScore.Result sparse = stats();
        if (Double.isFinite(sparse.cost)) throw new AssertionError("Partial trace scored");
        expect(sparse.text, "Cutscene · 1.0 s · 60.0 FPS");
        expect(sparse.text, "Transition · timing coverage below 90% · FPS withheld");
        expect(sparse.text, "65.0% of intervals · 0.67 s timed · 1.00 s route");
        expect(sparse.text, "Worst observed 33.3 ms · >25 / >42 ms 1 / 0");
        expect(sparse.text, "Gameplay · timing coverage below 90% · FPS withheld");
        expect(sparse.text, "75.0% of intervals · 1.50 s timed · 2.00 s route");
        expect(sparse.text, "Missing display timestamps · 14 real · 15 mid");
        String partial = sparse.text.substring(sparse.text.indexOf("Transition ·"));
        if (partial.contains(" FPS (") || partial.contains("excess/min") || partial.contains("P99"))
            throw new AssertionError("Unreliable estimates shown in sparse phase");

        fixture(1);
        for (int id = 80; id <= 84; ++id) bytes.putLong(at(id) + 88, 0);
        expect(report(), "90.0% of intervals");
        if (stats().cost != 0) throw new AssertionError("Rejected exact threshold");
        bytes.putLong(at(85) + 88, 0);
        expect(report(), "Transition · timing coverage below 90% · FPS withheld");

        // The number of timestamp pairs alone does not confirm enough
        // elapsed time. Keep the wall-time check independent.
        fixture(1);
        for (int id = 62; id <= COUNT; ++id)
            bytes.putLong(at(id) + 88, bytes.getLong(at(id) + 88) - Math.min(id - 61, 60) * (PERIOD - 12_000_000));
        String compressed = report();
        expect(compressed, "Incomplete · Transition timing coverage below 90% of phase duration");
        expect(compressed, "100.0% of intervals · 0.72 s timed · 1.00 s route");

        fixture(1);
        for (int id = 1; id <= COUNT; ++id) bytes.putLong(at(id) + 88, 0);
        expect(report(), "No confirmed intervals");
        expect(report(), "Incomplete");
        fixture(1);
        route = route.replace("cutscene", "fast_forward");
        expect(report(), "Fast-forward input unconfirmed");
        String request = route;
        route = route.replace("fast_forward", "fast_forward\n90000000 accelerated");
        expect(report(), "Incomplete · Fast-forward speed unverified");
        route = request;
        route = route.replace("fast_forward", "fast_forward\n50000000 a_down");
        expect(report(), "A held · speed unverified");
        if (!Double.isNaN(stats().cost) || !stats().fast) throw new AssertionError("Unverified speed ranked");
        route = route.replace("a_down", "a_down\n90000000 accelerated").replace("gameplay", "gameplay\n2500000000 motion");
        expect(report(), "Fast-forward");
        BenchmarkScore.Result fast = stats();
        if (fast.cost != 0 || !fast.fast || !fast.moved) throw new AssertionError("Fast-forward score");
        route = route.replace("done", "timeout");
        expect(report(), "Incomplete · Stopped early");
        if (!Double.isNaN(stats().cost)) throw new AssertionError("Partial result ranked");

        fixture(1);
        route = route.replace(242*PERIOD + " done", 202*PERIOD + " done");
        expect(report(), "Incomplete · Gameplay sample too short");
        fixture(1);
        route = route.replace(242*PERIOD + " done", 300*PERIOD + " done");
        expect(report(), "Incomplete · Partial trace");

        fixture(1);
        bytes.putInt(at(61) + 188, 2);
        expect(report(), "Incomplete · Display timing interrupted");
        fixture(1);
        bytes.putInt(at(61) + 180, 640);
        expect(report(), "Incomplete · 3× Smooth 60 unavailable");
        fixture(1);
        bytes.putInt(at(61) + 128, 128);
        expect(report(), "Incomplete · Swap failed");
        fixture(1);
        bytes.putLong(at(61), 0);
        mustThrow();
        fixture(1);
        route = route.replace("transition", "gameplay");
        mustThrow();
        fixture(1);
        bytes.putInt(8, 99);
        mustThrow();
        fixture(1);
        bytes = ByteBuffer.wrap(Arrays.copyOf(bytes.array(), 128));
        mustThrow();
        System.out.println("PASS   Per-phase EGL scoring, ring wrap, route and missing timing checks");
    }
}

package org.laststory.nativeport;

import java.io.IOException;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.Locale;

/** Exercise the same pass selection, score validation and comparison as the launcher. */
public final class BenchmarkPlanTest {
    private static final String EVENT = "f0001234";

    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void contains(String report, String expected) {
        check(report.contains(expected), "Missing " + expected + " in " + report);
    }

    private static void withheld(BenchmarkPlan plan, String why) {
        String text = plan.summary("Test phone", "Finished");
        contains(text, why);
        check(!text.contains("Lowest") && !text.contains(" ms/min"), "Ranked incomparable passes " + text);
    }

    private static void schedules() {
        BenchmarkPlan suite = new BenchmarkPlan(false);
        check(Arrays.equals(suite.order, new int[]{0, 3, 4, 5, 2, 1}), "Paired schedule");
        check(Arrays.equals(new BenchmarkPlan(true).order, new int[]{1, 3, 5}), "Fast schedule");
        for (int pass : suite.order) {
            // Independent wire values accepted by benchmark_storage.h.
            int graphics = BenchmarkPlan.graphics(pass);
            check(graphics == (pass >= 4 ? 556 : 12), "Wrong graphics for pass " + pass);
            check(BenchmarkPlan.performance(pass) == (pass == 2 || pass == 3 ? 131075 : 3),
                    "Wrong pacing for pass " + pass);
            GraphicsOptions options = new GraphicsOptions(graphics);
            check(options.is1080p60() && options.encode() == graphics, "3× Smooth 60 not preserved");
            check(GraphicsOptions.dimensions(options.scale).equals("1920×1344"), "Wrong internal dimensions");
            check(BenchmarkPlan.fast(pass) == (pass % 2 == 1), "Wrong speed");
            contains(BenchmarkPlan.title(pass), pass % 2 == 1 ? "Fast-forward" : "Normal");
        }
    }

    private static void comparisons() {
        // Standard is fastest on the normal route, Light effects on fast-forward.
        // 0.21 renderer wins on the equal-weight average.
        double[] costs = {0, 100, 20, 40, 120, 10};
        BenchmarkPlan suite = new BenchmarkPlan(false);
        for (int pass : suite.order) {
            check(suite.record(pass, "Complete", costs[pass], EVENT, true, "trace " + pass, "done"),
                    "Rejected good pass " + pass);
        }
        String report = suite.summary("Test phone", "Finished");
        contains(report, "6 of 6 passes measured");
        contains(report, "The 0.21 renderer keeps the previous upload and copy paths");
        contains(report, "Lowest measured delay · 0.21 renderer");
        contains(report, "Standard    50 ms/min");
        contains(report, "0.21 renderer    30 ms/min");
        contains(report, "Light effects    65 ms/min");
        int previous = -1;
        for (int pass : suite.order) {
            int at = report.indexOf("trace " + pass);
            check(at > previous, "Missing or reordered report");
            previous = at;
        }

        BenchmarkPlan quick = new BenchmarkPlan(true);
        for (int pass : quick.order)
            quick.record(pass, "Complete", costs[pass], EVENT, true, "trace", "done");
        String fast = quick.summary("Test phone", "Finished");
        contains(fast, "3 of 3 passes measured");
        contains(fast, "Lowest measured delay · Light effects");
        contains(fast, "Light effects    10 ms/min");
        check(!fast.contains("Normal"), "Unexpected normal-speed pass");
        quick.record(3, "Complete", 10.45, EVENT, true, "trace", "done");
        String tie = quick.summary("Test phone", "Finished");
        contains(tie, "Lowest scores tied");
        check(!tie.contains("Lowest measured delay"), "Advertised a winner with indistinguishable scores");

        suite.record(0, "Complete", 10, "deadbeef", true, "trace", "done");
        withheld(suite, "Different scenes reached");
        suite.record(0, "Complete", 10, EVENT, false, "trace", "done");
        withheld(suite, "Actor movement unverified");
        for (double n : new double[]{Double.NaN, Double.POSITIVE_INFINITY, Double.NEGATIVE_INFINITY}) {
            check(!suite.record(0, "Complete", n, EVENT, true, "trace", "done"), "Accepted nonfinite cost");
            withheld(suite, "5 of 6 passes measured");
        }
        check(!suite.record(0, "Complete", 0, "", true, "trace", "done"), "Missing event");
        withheld(suite, "5 of 6 passes measured");
        check(!suite.record(0, "Time limit", 0, EVENT, true, "trace", "no_field"), "Accepted timeout");
        withheld(suite, "Excluded · Last marker no_field");
    }

    private static void traceResults(String temp) throws IOException {
        BenchmarkPlan plan = new BenchmarkPlan(false);
        BenchmarkScoreTest.frames = Paths.get(temp, "frames.bin");
        BenchmarkScoreTest.events = Paths.get(temp, "events.tsv");
        BenchmarkScoreTest.fixture(1);
        String normal = BenchmarkScoreTest.route.replace("gameplay", "gameplay\n2500000000 motion");
        String fast = normal.replace("cutscene", "fast_forward\n50000000 a_down\n90000000 accelerated");
        for (int pass : plan.order) {
            BenchmarkScoreTest.bytes.putInt(32, BenchmarkPlan.performance(pass));
            BenchmarkScoreTest.bytes.putInt(36, BenchmarkPlan.graphics(pass));
            BenchmarkScoreTest.route = BenchmarkPlan.fast(pass) ? fast : normal;
            check(plan.record(pass, "Complete", BenchmarkScoreTest.stats(), "done"), "Rejected capture " + pass);
        }
        contains(plan.summary("Test phone", "Finished"), "Lowest scores tied");
        // A finished route can have missing display timestamps. Keep the
        // route evidence and the thermal status, but withhold the ranking.
        for (int id = 75; id <= 90; ++id)
            BenchmarkScoreTest.bytes.putLong(BenchmarkScoreTest.at(id) + 88, 0);
        check(!plan.record(1, "Complete", BenchmarkScoreTest.stats(), "done", 1, 2), "Ranked missing data");
        withheld(plan, "Standard · Fast-forward · Transition timing coverage below 90%");
        String partial = plan.summary("Test phone", "Finished");
        contains(partial, "Actor movement observed\nExcluded · Last marker done");
        contains(partial, "Android thermal status · Light → Moderate");
        BenchmarkScoreTest.fixture(1);
        BenchmarkScoreTest.route = normal;
        check(!plan.record(1, "Complete", BenchmarkScoreTest.stats(), "done"), "Ignored route mismatch");
        withheld(plan, "Incomplete · Wrong route");
        check(!plan.summary("Test phone", "Finished").contains("timing coverage below 90%"), "Stale issue");
        BenchmarkScoreTest.route = fast.replace("accelerated", "ignored");
        check(!plan.record(1, "Complete", BenchmarkScoreTest.stats(), "done"), "Unconfirmed acceleration");
        withheld(plan, "Fast-forward speed unverified");
        check(!plan.record(1, "Complete", null, ""), "Missing trace");
        withheld(plan, "No usable timing trace");
    }

    public static void main(String[] args) throws IOException {
        Locale.setDefault(Locale.FRANCE);
        schedules();
        comparisons();
        traceResults(args[0]);
        System.out.println("PASS   Benchmark schedules, presets, trace eligibility and comparisons");
    }
}

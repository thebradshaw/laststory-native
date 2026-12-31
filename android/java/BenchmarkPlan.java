package org.laststory.nativeport;

import java.util.Locale;

/** Even codes run at normal speed, odd codes request fast-forward. */
final class BenchmarkPlan {
    static final String[] NAME = {"Standard", "0.21 renderer", "Light effects"};
    // Average order is the same for every pair. Alternate which speed starts.
    final int[] order;
    private final String[] details = new String[6];
    private final String[] issues = new String[6];
    private final double[] cost = new double[6];
    private final String[] event = new String[6];
    private final boolean[] measured = new boolean[6];
    private final boolean[] motion = new boolean[6];

    BenchmarkPlan(boolean fastOnly) {
        order = fastOnly ? new int[]{1, 3, 5} : new int[]{0, 3, 4, 5, 2, 1};
    }

    static boolean fast(int pass) { return (pass & 1) != 0; }
    static String title(int pass) { return NAME[pass / 2] + (fast(pass) ? " · Fast-forward" : " · Normal"); }
    static int graphics(int pass) {
        int common = GraphicsOptions.PRESET_1080P60;
        return pass / 2 == 2 ? common | 32 | GraphicsOptions.HALF_RAYS : common;
    }
    static int performance(int pass) {
        // Static, direct uploads, batching, shader warm-up, dedicated presenter,
        // adaptive pacing and timing trace. No HUD or image samples.
        return pass / 2 == 1 ? 3 | 131072 : 3;
    }
    static String units(double n) { return String.format(Locale.ROOT, "%.0f ms/min", n); }

    // PowerManager thermal status at pass boundaries. This is a severity
    // scale, not a temperature reading or a measurement of GPU clock speed.
    private static final String[] THERMAL = {"None", "Light", "Moderate", "Severe", "Critical", "Emergency", "Shutdown"};
    boolean record(int pass, String status, BenchmarkScore.Result result, String lastEvent, int before, int after) {
        boolean accepted = record(pass, status, result, lastEvent);
        if (before >= 0 && before < THERMAL.length && after >= 0 && after < THERMAL.length)
            details[pass] += "\nAndroid thermal status · " + THERMAL[before] + " → " + THERMAL[after];
        return accepted;
    }

    boolean record(int pass, String status, BenchmarkScore.Result result, String lastEvent) {
        if (result == null) return record(pass, status, Double.NaN, "", false,
                "Incomplete · No usable timing trace", lastEvent);
        if (result.fast != fast(pass) && Double.isFinite(result.cost))
            return record(pass, status, Double.NaN, "", false, "Incomplete · Wrong route", lastEvent);
        boolean accepted = record(pass, status, result.cost, result.event, result.moved, result.text, lastEvent);
        issues[pass] = result.issue;
        return accepted;
    }

    boolean record(int pass, String status, double n, String id, boolean moved, String report, String lastEvent) {
        measured[pass] = "Complete".equals(status) && Double.isFinite(n) && !id.isEmpty();
        issues[pass] = null;
        cost[pass] = n;
        event[pass] = id;
        motion[pass] = moved;
        details[pass] = title(pass) + "   /   " + ("Complete".equals(status) ? "Route complete" : status) +
                (id.isEmpty() ? "" : "   /   " + id) + "\n" + report +
                (moved ? "\nActor movement observed" : "\nActor movement unverified") +
                (measured[pass] ? "" : "\nExcluded" + (lastEvent.isEmpty() ? "" : " · Last marker " + lastEvent));
        return measured[pass];
    }

    String summary(String device, String state) {
        StringBuilder text = new StringBuilder(state).append("\n").append(device).append("\n\n");
        boolean complete = true, same = true, moving = true;
        String id = null;
        int count = 0;
        for (int pass : order) {
            if (!measured[pass]) { complete = false; continue; }
            ++count;
            if (id == null) id = event[pass];
            else if (!id.equals(event[pass])) same = false;
            if (!motion[pass]) moving = false;
        }
        boolean compare = complete && same && moving;
        text.append(count).append(" of ").append(order.length).append(" passes measured\n");
        if (!same) text.append("Different scenes reached. Comparison withheld.\n");
        else if (!moving) text.append("Actor movement unverified. Comparison withheld.\n");
        else if (!complete) text.append("All scheduled passes must qualify for a comparison.\n");
        for (int pass : order) if (issues[pass] != null)
            text.append(title(pass)).append(" · ").append(issues[pass]).append('\n');
        double best = Double.POSITIVE_INFINITY;
        String lowest = "";
        StringBuilder scores = new StringBuilder();
        for (int i = 0; i < 3; ++i) {
            int normal = i * 2, ff = normal + 1;
            if (!measured[ff] || (order.length == 6 && !measured[normal])) continue;
            double n = order.length == 6 ? (cost[normal] + cost[ff]) / 2 : cost[ff];
            if (n < best) { best = n; lowest = NAME[i]; }
            scores.append(NAME[i]).append("    ").append(units(n)).append('\n');
        }
        if (compare) {
            int ties = 0;
            for (int pass = 1; pass < 6; pass += 2) {
                double n = order.length == 6 ? (cost[pass-1] + cost[pass]) / 2 : cost[pass];
                if (Math.round(n) == Math.round(best)) ++ties;
            }
            text.append(ties == 1 ? "Lowest measured delay · " + lowest : "Lowest scores tied")
                .append("\n").append(scores).append("One sample per condition. Settings unchanged.\n");
        }
        text.append("\n3× Smooth 60 · interpolated\n")
            .append("Standard uses the new renderer. The 0.21 renderer keeps the previous upload and copy paths. ")
            .append("Light effects disables bloom and halves ray resolution.\n")
            .append("Lower is smoother. Scores count extra display time for gaps over 25 ms per minute. ")
            .append("Phases and tested speeds have equal weight.\n");
        for (int pass : order) if (details[pass] != null) text.append("\n").append(details[pass]).append("\n");
        return text.toString();
    }
}

package org.laststory.nativeport;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Exercise the Android report path against events produced by the native runner. */
public final class BenchmarkSuiteTest {
    public static void main(String[] args) throws Exception {
        File suite = new File(args[0], "benchmark20/123");
        BenchmarkPlan plan = new BenchmarkPlan(false);
        for (int i : plan.order) {
            File dir = new File(suite, "pass" + i);
            BenchmarkScore.Result result = BenchmarkScore.evaluate(new File(dir, "trace15/frames.bin"),
                    new File(dir, "events.tsv"));
            if (!plan.record(i, "Complete", result, "done") || !result.moved || result.cost <= 0 ||
                    !result.text.contains("worst 33.3 ms") || !result.event.equals("00000085"))
                throw new AssertionError(result.text);
            String metadata = "version=0.5.2\naudio_mode=1\ncpu=device-wiikit\nllvm=21.1.8\noptimisation=O1\n" +
                    "code_bytes=61215840\ncode_age_s=600\nprepared_sources=97\npass=" + i +
                    "\nresult=Complete\neligible=true\nperformance=" +
                    BenchmarkPlan.performance(i) + "\ngraphics=" + BenchmarkPlan.graphics(i) + "\n";
            Files.write(new File(dir, "meta.txt").toPath(), metadata.getBytes(StandardCharsets.UTF_8));
        }
        String summary = plan.summary("Simulated phone", "Complete");
        if (!summary.contains("6 of 6 passes measured") || !summary.contains("Lowest scores tied"))
            throw new AssertionError(summary);
        Files.write(new File(suite, "summary.txt").toPath(), summary.getBytes(StandardCharsets.UTF_8));
        BenchmarkArchive.write(suite, Files.newOutputStream(new File(args[0], "suite.zip").toPath()));
    }
}

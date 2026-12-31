package org.laststory.nativeport;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.StandardCopyOption;
import java.util.Random;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Runs on the launcher's side of the process boundary. Never load SDL here. */
public final class BenchmarkActivity extends Activity {
    private static final int PLAY = 80, EXPORT = 81;
    private static final int MINT = 0xff83ddc9, PAPER = 0xfff6f2e8;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private BenchmarkPlan plan;
    private File root, suite;
    private int session, next, heat, preparedSources, audioMode;
    private boolean running, inGame, busy, resumed;
    private volatile boolean cancelled;
    private String device;
    private TextView status, text;
    private Button full, fast, export, back;
    private ScrollView scroll;
    private final Runnable startNext = this::launch;

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private TextView label(LinearLayout parent, String value, int size, int color) {
        TextView t = new TextView(this);
        t.setText(value);
        t.setTextColor(color);
        t.setTextSize(size);
        t.setPadding(0, dp(5), 0, dp(5));
        t.setLineSpacing(dp(2), 1f);
        parent.addView(t);
        return t;
    }

    private Button action(LinearLayout row, String name, boolean primary, Runnable run) {
        Button b = new Button(this);
        b.setText(name);
        b.setAllCaps(false);
        b.setTextSize(14);
        b.setTextColor(primary ? 0xff0c1822 : PAPER);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setOnClickListener(v -> run.run());
        b.setPadding(dp(5), dp(5), dp(5), dp(5));
        b.setMinWidth(0);
        GradientDrawable shape = new GradientDrawable();
        shape.setCornerRadius(dp(12));
        shape.setColor(primary ? MINT : 0xff1c3542);
        b.setBackground(shape);
        b.setOnFocusChangeListener((view, focus) -> shape.setStroke(dp(2), focus ? 0xffffcc80 : 0));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, -2, 1f);
        params.setMargins(0, dp(5), dp(8), dp(5));
        row.addView(b, params);
        return b;
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        root = new File(getFilesDir(), "benchmark20");
        device = "TLS " + ImportActivity.VERSION + (BuildVariant.DEVICE ? " WiiKit" : " Static") + "  ·  " + Build.MODEL + "  ·  API " + Build.VERSION.SDK_INT;
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(0xff0c1822);
        panel.setOnApplyWindowInsetsListener((v, bars) -> {
            v.setPadding(dp(24) + bars.getSystemWindowInsetLeft(), dp(12) + bars.getSystemWindowInsetTop(),
                    dp(16) + bars.getSystemWindowInsetRight(), dp(10) + bars.getSystemWindowInsetBottom());
            return bars;
        });
        status = label(panel, "", 15, MINT);
        status.setTypeface(Typeface.DEFAULT_BOLD);
        scroll = new ScrollView(this);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(body);
        panel.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        text = label(body, "", 15, PAPER);
        text.setTextIsSelectable(true);
        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        panel.addView(actions);
        full = action(actions, "Run all 6", true, () -> begin(false));
        fast = action(actions, "Fast only · 3", false, () -> begin(true));
        export = action(actions, "Export ZIP", false, this::export);
        back = action(actions, "Back", false, this::stopOrLeave);
        setContentView(panel);
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::stopOrLeave);
        session = getPreferences(MODE_PRIVATE).getInt("suite", 0);
        if (session > 0) suite = new File(root, Integer.toString(session));
        String header = "Gameplay benchmark    /    3× Smooth 60";
        String intro = (BuildVariant.DEVICE ? "After compilation, let the phone cool before benchmarking.\n\n" : "")
                + "The benchmark selects New Game, plays the first eligible cutscene, then walks and turns the camera. "
                + "Run all 6 compares Standard, 0.21 renderer and Light effects at normal speed and with fast-forward. "
                + "The 0.21 renderer uses the previous uploads and framebuffer copies. Fast only runs the three fast-forward passes.\n\n"
                + "The first run prepares shaders and is excluded from scores. Each pass starts automatically with the same prepared shaders and separate saves. Completed suites keep the prepared shaders for normal play. "
                + "This can take several minutes. Stop at any time with Back.\n\n"
                + "A new suite replaces the previous benchmark. Export saves timings, scene markers, device model and settings only.";
        if (suite != null && new File(suite, "summary.txt").isFile()) {
            try {
                show(header, read(new File(suite, "summary.txt")) + "\n" + intro);
            } catch (IOException e) { show("Could not load the last result", intro); }
        } else show(header, intro);
    }

    private void show(String title, String body) {
        status.setText(title);
        text.setText(body);
        scroll.scrollTo(0, 0);
        for (Button b : new Button[]{full, fast, export}) b.setVisibility(running ? View.GONE : View.VISIBLE);
        back.setText(running ? "Stop suite" : "Back");
        full.setEnabled(!busy);
        fast.setEnabled(!busy);
        back.setEnabled(!busy || running);
        export.setEnabled(!busy && suite != null && new File(suite, "summary.txt").isFile());
        export.setAlpha(export.isEnabled() ? 1f : .4f);
        if (running) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    private static void clear(File f) throws IOException {
        if (Files.isDirectory(f.toPath(), LinkOption.NOFOLLOW_LINKS)) {
            File[] entries = f.listFiles();
            if (entries == null) throw new IOException("Folder unavailable");
            for (File entry : entries) clear(entry);
        }
        Files.deleteIfExists(f.toPath());
    }

    private static String read(File file) throws IOException {
        if (file.length() > 131072) throw new IOException("Report too large");
        return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8).trim();
    }

    private static void save(File folder, String name, String value) throws IOException {
        File temp = new File(folder, name + ".tmp");
        Files.write(temp.toPath(), value.getBytes(StandardCharsets.UTF_8));
        Files.move(temp.toPath(), new File(folder, name).toPath(), StandardCopyOption.ATOMIC_MOVE,
                StandardCopyOption.REPLACE_EXISTING);
    }

    private void begin(boolean fastOnly) {
        if (running || busy) return;
        if (getFilesDir().getUsableSpace() < 96L * 1024 * 1024) {
            status.setText("Allow at least 96 MB of free space");
            return;
        }
        plan = new BenchmarkPlan(fastOnly);
        audioMode = ImportActivity.savedAudioMode(this);
        next = -1;  // Unscored route, then the existing balanced order.
        preparedSources = 0;
        cancelled = false;
        running = busy = true;
        show("Preparing suite", "3× Smooth 60    /    " + plan.order.length + " passes");
        File prior = suite;
        worker.execute(() -> {
            try {
                Files.createDirectories(root.toPath());
                if (!Files.isDirectory(root.toPath(), LinkOption.NOFOLLOW_LINKS)) throw new IOException();
                int key = 1 + new Random().nextInt(200000000);
                File dir = new File(root, Integer.toString(key));
                if (!dir.mkdir()) throw new IOException();
                save(dir, "summary.txt", plan.summary(device, "No completed passes"));
                if (!getPreferences(MODE_PRIVATE).edit().putInt("suite", key).commit()) throw new IOException();
                if (prior != null) clear(prior);
                ui.post(() -> {
                    session = key;
                    suite = dir;
                    ready("");
                });
            } catch (IOException | RuntimeException e) { ui.post(this::storageError); }
        });
    }

    private void storageError() {
        busy = running = false;
        show("Benchmark stopped", "Could not save the benchmark. Check internal storage.");
    }

    private void schedule() {
        ui.removeCallbacks(startNext);
        if (resumed && hasWindowFocus() && running && !inGame && !busy)
            ui.postDelayed(startNext, 1000);
    }

    private void ready(String report) {
        busy = false;
        if (cancelled || next == plan.order.length) {
            running = false;
            show(cancelled ? "Suite stopped" : "Benchmark complete", report);
            return;
        }
        if (next < 0) {
            show("Preparing shaders    /    Unscored", "One automatic run prepares this route before timing begins.");
            schedule();
            return;
        }
        show("Pass " + (next + 1) + " of " + plan.order.length + "    /    " +
                BenchmarkPlan.title(plan.order[next]), "Starting automatically…\n\n" + report);
        schedule();
    }

    private int thermal() {
        if (Build.VERSION.SDK_INT < 29) return -1;
        PowerManager power = getSystemService(PowerManager.class);
        return power == null ? -1 : power.getCurrentThermalStatus();
    }

    private int currentPass() {
        return next < 0 ? (plan.order.length == 3 ? 7 : 6) : plan.order[next];
    }

    private void launch() {
        if (!running || inGame || busy || !resumed || !hasWindowFocus()) return;
        int pass = currentPass();
        heat = thermal();
        Intent game = new Intent(this, MainActivity.class)
                .putExtra("benchmark", session * 10 + pass)
                .putExtra("label", next < 0 ? "Preparing shaders" : (next + 1) + "/" + plan.order.length + "   ·   " + BenchmarkPlan.title(pass))
                .putExtra("performance", next < 0 ? 3 | 32 : BenchmarkPlan.performance(pass))
                .putExtra(MainActivity.AUDIO_MODE, audioMode)
                .putExtra("graphics", next < 0 ? GraphicsOptions.PRESET_1080P60 : BenchmarkPlan.graphics(pass))
                .putExtra(TouchOverlay.MODE, TouchOverlay.OFF);
        try {
            inGame = true;
            startActivityForResult(game, PLAY);
        } catch (RuntimeException e) {
            inGame = running = false;
            show("Could not start the game", text.getText().toString());
        }
    }

    private String cpuMetadata() {
        if (!BuildVariant.DEVICE) return "static-ndk";
        File image = new File(new File(getFilesDir(), "game"), AotIntegrity.IMAGE);
        long stamp = image.lastModified();
        long age = stamp > 0 ? Math.max(0, (System.currentTimeMillis() - stamp) / 1000) : -1;
        return "device-wiikit\nllvm=21.1.8\noptimisation=O1\ncode_bytes=" + image.length() +
                "\ncode_age_s=" + age;
    }

    private void collect(int code, Intent data) {
        inGame = false;
        busy = true;
        cancelled = code != RESULT_OK;
        String result = data != null ? data.getStringExtra("reason") : null;
        final String reason = result == null ? "Interrupted" : result;
        int pass = currentPass();
        int after = thermal();
        boolean preparation = next < 0;
        if (preparation) show("Checking prepared shaders", "Verifying the route…");
        else show("Checking pass " + (next+1), BenchmarkPlan.title(pass));
        worker.execute(() -> {
            try {
                // The result callback may precede SDL's onDestroy in :game.
                // Wait outside the UI thread for the previous process to drain.
                Thread.sleep(1600);
                File dir = new File(suite, preparation ? "preparation" : "pass" + pass);
                File events = new File(dir, "events.tsv");
                File frames = new File(dir, "trace15/frames.bin");
                BenchmarkScore.Result score = null;
                String marker = "";
                if (events.isFile()) {
                    String s = read(events);
                    marker = s.substring(s.lastIndexOf(' ') + 1);
                }
                if (preparation) {
                    int count = !cancelled && "Complete".equals(reason) && "done".equals(marker)
                            ? BenchmarkArchive.preparedSources(dir) : 0;
                    boolean ok = !cancelled && count > 0;
                    String report = ok ? "Prepared " + count + " shader sources · unscored"
                            : cancelled ? "Shader preparation stopped."
                            : "Shader preparation incomplete. No timed runs started. Check storage and retry.";
                    save(suite, "summary.txt", report);
                    // An incomplete run might still own this directory. The next
                    // suite retires it along with the rest of the previous run.
                    if (ok) {
                        clear(new File(dir, "nand"));
                        clear(new File(dir, "logs"));
                        clear(new File(dir, "trace15"));
                    }
                    ui.post(() -> {
                        if (!ok) cancelled = true;
                        preparedSources = count;
                        next = 0;
                        ready(report);
                    });
                    return;
                }
                if (frames.isFile()) {
                    for (int i = 0; i < 8; ++i) {
                        try {
                            score = BenchmarkScore.evaluate(frames, events);
                            break;
                        } catch (IOException invalid) {
                            if (i < 7) Thread.sleep(250);
                        }
                    }
                }
                boolean eligible = plan.record(pass, reason, score, marker, heat, after);
                if (dir.isDirectory()) {
                    save(dir, "meta.txt", "version=" + ImportActivity.VERSION + "\nmodel=" + Build.MODEL
                            + "\ncpu=" + cpuMetadata() + "\nprepared_sources=" + preparedSources
                            + "\napi=" + Build.VERSION.SDK_INT + "\npass=" + pass + "\norder=" + (next + 1)
                            + "\nresult=" + reason + "\neligible=" + eligible + "\nprofile=" + BenchmarkPlan.title(pass)
                            + "\nperformance=" + BenchmarkPlan.performance(pass) + "\ngraphics=" + BenchmarkPlan.graphics(pass)
                            + "\naudio_mode=" + audioMode
                            + "\nthermal_before=" + heat + "\nthermal_after=" + after + "\nthumbnails=false\n");
                    if (score != null) {
                        clear(new File(dir, "gx-es-v2"));
                        clear(new File(dir, "nand"));
                        clear(new File(dir, "logs"));
                    }
                }
                int completed = next + 1;
                String report = plan.summary(device + "\nShared starting cache · " + preparedSources + " sources", (cancelled ? "Stopped · " : "") +
                        completed + " of " + plan.order.length + " passes attempted");
                if (!cancelled && completed == plan.order.length) {
                    int added = BenchmarkArchive.retainPrepared(new File(suite, "preparation"), getCacheDir());
                    if (added != 0) report += "\nSaved " + added + " new shader sources for normal play.\n";
                }
                String finalReport = report;
                save(suite, "summary.txt", finalReport);
                if (cancelled || completed == plan.order.length) clear(new File(suite, "preparation"));
                ui.post(() -> { ++next; ready(finalReport); });
            } catch (IOException | RuntimeException | InterruptedException e) { ui.post(this::storageError); }
        });
    }

    private void export() {
        if (busy || running || suite == null) return;
        try {
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("application/zip").putExtra(Intent.EXTRA_TITLE,
                            "TLS-Benchmark-" + ImportActivity.VERSION + ".zip"), EXPORT);
        } catch (RuntimeException error) { status.setText("No document picker available"); }
    }

    @Override protected void onActivityResult(int request, int code, Intent data) {
        super.onActivityResult(request, code, data);
        if (request == PLAY && inGame && running) collect(code, data);
        if (request != EXPORT || data == null || code != RESULT_OK || suite == null) return;
        Uri uri = data.getData();
        if (uri == null) return;
        busy = true;
        String body = text.getText().toString();
        show("Exporting timings…", body);
        worker.execute(() -> {
            try (OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
                if (out == null) throw new IOException();
                BenchmarkArchive.write(suite, out);
            } catch (IOException | RuntimeException e) {
                ui.post(() -> { busy = false; show("Export failed", body); });
                return;
            }
            ui.post(() -> { busy = false; show("Benchmark ZIP saved", body); });
        });
    }

    @Override protected void onResume() { super.onResume(); resumed = true; schedule(); }
    @Override protected void onPause() { resumed = false; ui.removeCallbacks(startNext); super.onPause(); }
    @Override public void onWindowFocusChanged(boolean focus) { super.onWindowFocusChanged(focus); schedule(); }
    @Override protected void onDestroy() {
        resumed = false;
        ui.removeCallbacks(startNext);
        worker.shutdown();
        super.onDestroy();
    }

    private void stopOrLeave() {
        if (!running) { if (!busy) finish(); return; }
        cancelled = true;
        ui.removeCallbacks(startNext);
        if (!busy) ready(text.getText().toString());
        else status.setText("Finishing current report…");
    }
    @Override public void onBackPressed() { stopOrLeave(); }
}

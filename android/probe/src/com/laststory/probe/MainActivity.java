package com.laststory.probe;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.GameManager;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PerformanceHintManager;
import android.os.PowerManager;
import android.os.StatFs;
import android.view.Display;
import android.view.InputDevice;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

// The Last Story on Android: phone check. Runs the native checks in probe.c, adds what only
// Android's own APIs know (screen modes, heat, pads), and lets the player share the report.
public class MainActivity extends Activity {
    static { System.loadLibrary("probe"); }
    static native String runChecks(String nativeLibDir, String filesDir);
    static native double[] heatStep(double seconds);

    private TextView text;
    private ScrollView scroll;
    private final StringBuilder report = new StringBuilder();
    private final Handler ui = new Handler(Looper.getMainLooper());
    private volatile boolean busy;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(24, 48, 24, 24);
        LinearLayout row1 = new LinearLayout(this), row2 = new LinearLayout(this);
        Button heat = button("Heat test (3 min)"), share = button("Share report"), copy = button("Copy"),
               pads = button("List pads");
        row1.addView(heat); row1.addView(pads);
        row2.addView(share); row2.addView(copy);
        text = new TextView(this);
        text.setTypeface(Typeface.MONOSPACE);
        text.setTextSize(11);
        text.setTextIsSelectable(true);
        scroll = new ScrollView(this);
        scroll.addView(text);
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1f));
        // Buttons at the bottom, under the thumb. Android 15+ draws apps under the status bar,
        // the camera hole and the gesture bar, so keep everything inside those (check 1 hid
        // its top row of buttons under the status bar).
        root.addView(row1); root.addView(row2);
        root.setOnApplyWindowInsetsListener((v, in) -> {
            android.graphics.Insets bars = in.getInsets(android.view.WindowInsets.Type.systemBars()
                                                        | android.view.WindowInsets.Type.displayCutout());
            v.setPadding(24 + bars.left, 24 + bars.top, 24 + bars.right, 24 + bars.bottom);
            return android.view.WindowInsets.CONSUMED;
        });
        setContentView(root);

        heat.setOnClickListener(v -> heatTest());
        pads.setOnClickListener(v -> { add("\n== Pads ==\n" + padList()); });
        share.setOnClickListener(v -> {
            Intent i = new Intent(Intent.ACTION_SEND);
            i.setType("text/plain");
            i.putExtra(Intent.EXTRA_SUBJECT, "Last Story phone check");
            i.putExtra(Intent.EXTRA_TEXT, report.toString());
            startActivity(Intent.createChooser(i, "Share report"));
        });
        copy.setOnClickListener(v -> {
            ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            cm.setPrimaryClip(ClipData.newPlainText("Last Story phone check", report.toString()));
            Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show();
        });

        add("The Last Story on Android: phone check 2\n");
        add("Running checks, about 15 seconds...\n");
        add(deviceInfo());
        busy = true;
        new Thread(() -> {
            String r;
            try { r = runChecks(getApplicationInfo().nativeLibraryDir, getFilesDir().getAbsolutePath()); }
            catch (Throwable t) { r = "\nnative checks crashed: " + t + "\n"; }
            final String fr = r;
            ui.post(() -> { add(fr); add("\n== Pads ==\n" + padList()); add("\nDone. Tap Heat test (3 min) below next, then Share report.\n"); busy = false; });
        }).start();
    }

    private Button button(String label) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setLayoutParams(new LinearLayout.LayoutParams(0, -2, 1f));
        return b;
    }

    private void add(String s) {
        report.append(s);
        text.setText(report);
        scroll.post(() -> scroll.fullScroll(ScrollView.FOCUS_DOWN));
    }

    private String deviceInfo() {
        StringBuilder s = new StringBuilder("\n== Phone ==\n");
        s.append("Model: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append('\n');
        if (Build.VERSION.SDK_INT >= 31)
            s.append("Chip: ").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL).append('\n');
        s.append("Android ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT)
         .append("), build ").append(Build.DISPLAY).append('\n');
        ActivityManager am = (ActivityManager) getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(mi);
        s.append(String.format("Memory: %.1f GB, %.1f GB free now\n", mi.totalMem / 1e9, mi.availMem / 1e9));
        s.append("Largest app memory: ").append(am.getLargeMemoryClass()).append(" MB (Java side only)\n");
        StatFs fs = new StatFs(getFilesDir().getAbsolutePath());
        s.append(String.format("Free storage: %.1f GB\n", fs.getAvailableBytes() / 1e9));
        Display d = getDisplay();
        if (d != null) {
            Display.Mode m = d.getMode();
            s.append("Screen: ").append(m.getPhysicalWidth()).append('x').append(m.getPhysicalHeight())
             .append(" at ").append(Math.round(m.getRefreshRate())).append(" Hz now; modes:");
            for (Display.Mode o : d.getSupportedModes())
                s.append(' ').append(o.getPhysicalWidth()).append('x').append(o.getPhysicalHeight())
                 .append('@').append(Math.round(o.getRefreshRate()));
            s.append('\n');
        }
        PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
        s.append("Heat status: ").append(pm.getCurrentThermalStatus());
        if (Build.VERSION.SDK_INT >= 30) s.append(String.format(", headroom %.2f", pm.getThermalHeadroom(10)));
        s.append(" (0 = cool; headroom 1.0 = about to slow down)\n");
        s.append("Battery saver: ").append(pm.isPowerSaveMode() ? "on" : "off").append('\n');
        if (Build.VERSION.SDK_INT >= 31) {
            PerformanceHintManager ph = getSystemService(PerformanceHintManager.class);
            s.append("Performance hints: ").append(ph == null ? "no" :
                     "yes, rate " + ph.getPreferredUpdateRateNanos() / 1000 + " us").append('\n');
            GameManager gm = getSystemService(GameManager.class);
            if (gm != null) s.append("Game mode: ").append(gm.getGameMode()).append('\n');
        }
        return s.toString();
    }

    private String padList() {
        StringBuilder s = new StringBuilder();
        int n = 0;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice dev = InputDevice.getDevice(id);
            if (dev == null) continue;
            int src = dev.getSources();
            boolean pad = (src & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                       || (src & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
            if (!pad) continue;
            n++;
            s.append(String.format("%s (vendor %04x, product %04x)%s\n", dev.getName(), dev.getVendorId(),
                     dev.getProductId(), dev.getVibratorManager().getVibratorIds().length > 0 ? ", rumble" : ""));
        }
        if (n == 0) s.append("No pad connected. Pair one over Bluetooth and tap List pads.\n");
        return s.toString();
    }

    private void heatTest() {
        if (busy) { Toast.makeText(this, "Still running", Toast.LENGTH_SHORT).show(); return; }
        busy = true;
        add("\n== Heat test: fast core flat out for 3 minutes ==\n");
        add(" time  rounds/ms   clock  heat  headroom\n");
        PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
        new Thread(() -> {
            double first = 0, last = 0;
            for (int i = 1; i <= 18; i++) {
                double[] r = heatStep(10.0);
                if (i == 1) first = r[0];
                last = r[0];
                String line = String.format("%4ds  %9.0f  %5.0f MHz  %d  %.2f\n", i * 10, r[0], r[1],
                        pm.getCurrentThermalStatus(), Build.VERSION.SDK_INT >= 30 ? pm.getThermalHeadroom(0) : -1f);
                ui.post(() -> add(line));
            }
            final String end = String.format("After 3 minutes the fast core gives %.0f%% of its cool speed.\n",
                                             100.0 * last / first);
            ui.post(() -> { add(end); busy = false; });
        }).start();
    }
}

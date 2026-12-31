package org.laststory.nativeport;

import android.app.AlertDialog;
import java.io.File;
import java.io.IOException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.view.View;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

// SDL owns the surface and gamepad. Keep the report readable even if EGL fails.
public final class MainActivity extends SDLActivity {
    static final String AUDIO_MODE = "audioMode";
    static final String GAME_LANGUAGE = "gameLanguage";
    static final String UNDUB = "undub";
    static final String HD_TEXTURES = "hdTextures";
    private SaveArchive saveLock;
    private String gameLibrary;

    @Override protected String getMainSharedObject() {
        return gameLibrary != null ? gameLibrary : super.getMainSharedObject();
    }

    @Override public void loadLibraries() {
        // Hold the lock across pause/resume. A trial copies the regular saves
        // on entry, while a benchmark runs with independent temporary data.
        if (getPackageName().endsWith(".portable") && !isDiagnostic() && benchmarkId() == 0) {
            try {
                saveLock = new SaveArchive(getFilesDir());
            } catch (java.io.IOException error) {
                throw new IllegalStateException("Save storage unavailable. Finish any save transfer and retry.", error);
            }
        }
        // WiiKit reads this when it opens the disc. Only the private game
        // process gets the overlay, never the importer or the compiler.
        if (getPackageName().endsWith(".portable")) {
            File root = new File(getFilesDir(), "undub");
            boolean use = saveLock != null && getIntent().getBooleanExtra(UNDUB, false)
                    && new File(root, "ready.txt").isFile() && !new File(root, "disabled").exists();
            File textures = new File(getFilesDir(), "hdtextures");
            boolean hd = saveLock != null && getIntent().getBooleanExtra(HD_TEXTURES, false)
                    && new File(textures, "ready.txt").isFile() && !new File(textures, "disabled").exists();
            try {
                if (use) android.system.Os.setenv("WIIKIT_OVERLAY", root.getAbsolutePath(), true);
                else android.system.Os.unsetenv("WIIKIT_OVERLAY");
                if (hd) android.system.Os.setenv("WIIKIT_HDTEX", textures.getAbsolutePath(), true);
                else android.system.Os.unsetenv("WIIKIT_HDTEX");
            } catch (android.system.ErrnoException e) {
                throw new IllegalStateException("Could not select game content.", e);
            }
        }
        if (!BuildVariant.DEVICE || isDiagnostic()) {
            super.loadLibraries();
            return;
        }
        // SDL also opens this path on its native thread. Both normal play and
        // every benchmark pass must enter the same locally signed runtime.
        File game = new File(getFilesDir(), "game");
        try {
            if (!RuntimeStamp.current(game) || !AotIntegrity.valid(game))
                throw new IOException("Missing or damaged WiiKit library.");
        } catch (IOException error) {
            throw new UnsatisfiedLinkError(error.getMessage() + " Reopen the launcher to repair it.");
        }
        System.loadLibrary("SDL3");
        gameLibrary = new File(game, AotIntegrity.IMAGE).getAbsolutePath();
        System.load(gameLibrary);
    }

    private TextView details, pad, status, fps, shaderStatus;
    private TouchOverlay touch;
    private View performanceStrip;
    private PauseMenu pauseMenu;
    private boolean playSession, pauseStickHeld;
    private final PauseNavigation.OpenKey pauseKey = new PauseNavigation.OpenKey();
    private static native void nativePlayPaused(boolean paused);
    private static native void nativeControllerSwaps(boolean ab, boolean xy);
    private static native void nativeTouch(int buttons, float lx, float ly, float rx, float ry, boolean clear);
    private static native int nativeColorMode(int mode);
    private static native void nativeTracePoint(float x, float y);
    private static native void nativeTraceMark();
    private static native void nativeCadenceVote(float rate);
    private static native String nativeTraceReport();
    private static final String[] COLOR_MODES = {"Original", "Precise", "Highlights"};
    private String lastSample = "";
    private int colorMode = 2;
    private boolean choosing, tracing, traceGesture;
    private long traceDeadline;

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private TextView label(LinearLayout parent, int size, int colour, String text) {
        TextView view = new TextView(this);
        view.setTextSize(size);
        view.setTextColor(colour);
        view.setText(text);
        parent.addView(view);
        return view;
    }

    // Short launches need no loading flash. Longer ones update in place.
    private final Runnable revealShaders = () -> {
        if (shaderStatus != null && pauseMenu == null && !isFinishing() && !isDestroyed())
            shaderStatus.setVisibility(android.view.View.VISIBLE);
    };

    public void showShaderProgress(final String text) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            if (text.isEmpty() || details != null) {
                clearShaderProgress();
                return;
            }
            if (shaderStatus == null) {
                shaderStatus = new TextView(this);
                shaderStatus.setTextSize(16);
                shaderStatus.setGravity(Gravity.CENTER);
                shaderStatus.setTextColor(0xffb2f4e4);
                shaderStatus.setPadding(dp(24), dp(14), dp(24), dp(14));
                android.graphics.drawable.GradientDrawable bg = new android.graphics.drawable.GradientDrawable();
                bg.setColor(0xf20c1822);
                bg.setCornerRadius(dp(12));
                shaderStatus.setBackground(bg);
                shaderStatus.setVisibility(android.view.View.INVISIBLE);
                addContentView(shaderStatus, new android.widget.FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
                shaderStatus.postDelayed(revealShaders, 300);
            }
            shaderStatus.setText(text);
        });
    }

    private void clearShaderProgress() {
        if (shaderStatus == null) return;
        shaderStatus.removeCallbacks(revealShaders);
        if (shaderStatus.getParent() instanceof ViewGroup)
            ((ViewGroup)shaderStatus.getParent()).removeView(shaderStatus);
        shaderStatus = null;
    }

    private void panel() {
        clearShaderProgress();
        if (details != null) return;
        playSession = false;
        if (pauseMenu != null) {
            detach(pauseMenu);
            pauseMenu = null;
        }
        if (touch != null) {
            touch.reset();
            touch.setVisibility(android.view.View.GONE);
            touch = null;
        }
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff0c1822);
        scroll.setFillViewport(true);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setGravity(Gravity.CENTER_VERTICAL);
        body.setPadding(dp(36), dp(22), dp(36), dp(22));
        scroll.addView(body);
        label(body, 12, 0xff7ddbc8, "THE LAST STORY    /    NATIVE    +    ANDROID     " + (getPackageName().endsWith(".portable") ? "0.5.2" : "0.1"))
                .setLetterSpacing(0.10f);
        status = label(body, 26, 0xfff6f2e8, "Checking runtime…");
        status.setTypeface(Typeface.DEFAULT_BOLD);
        label(body, 14, 0xff94adbd, Build.MANUFACTURER + " " + Build.MODEL +
                "     /     Android " + Build.VERSION.RELEASE + "     /     " + Build.SUPPORTED_ABIS[0]);
        details = label(body, 14, 0xffe0e9f0, "Initialising SDL and the PowerPC test");
        details.setTypeface(Typeface.MONOSPACE);
        details.setLineSpacing(dp(3), 1);
        details.setPadding(0, dp(14), 0, dp(12));
        pad = label(body, 15, 0xff7ddbc8, "Checking controller…");
        pad.setPadding(0, 0, 0, dp(10));
        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        body.addView(actions);
        Button copy = new Button(this);
        copy.setText("Copy report");
        copy.setAllCaps(false);
        copy.setOnClickListener(v -> {
            ClipboardManager cb = (ClipboardManager)getSystemService(CLIPBOARD_SERVICE);
            cb.setPrimaryClip(ClipData.newPlainText("TLS Native diagnostics",
                    Build.MODEL + " / API " + Build.VERSION.SDK_INT + "\n" +
                    details.getText() + "\n" + pad.getText()));
            if (Build.VERSION.SDK_INT < 33) Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show();
        });
        actions.addView(copy);
        Button exit = new Button(this);
        exit.setText("Close");
        exit.setAllCaps(false);
        exit.setOnClickListener(v -> finish());
        actions.addView(exit);
        if (isDiagnostic())
            label(actions, 13, 0xff94adbd, "    Diagnostics only   /   No game data required");
        addContentView(scroll, new ViewGroup.LayoutParams(-1, -1));
    }

    // Fixed-source 60 can restrict the compositor to alternate latches.
    // Permit the intervening refresh only on a compatible 120 Hz surface.
    // This does not ask the renderer to produce 120 pictures per second.
    private Runnable renewRate;
    private boolean steadyRate;
    public void preferSteadyRate() {
        if (Build.VERSION.SDK_INT < 31) return;
        runOnUiThread(() -> {
            if (steadyRate || isFinishing() || isDestroyed() || !playSession) return;
            steadyRate = true;
            if (renewRate != null) renewRate.run();
        });
    }

    @Override protected SDLSurface createSDLSurface(Context context) {
        // Match TlsGraphicsOptions::decode and the launcher's inverted pacing bit.
        final boolean smooth = (graphicsOptions() & (8 | 1024)) == 8;
        if (Build.VERSION.SDK_INT < 30 || !getPackageName().endsWith(".portable") ||
                isDiagnostic() || !smooth || (performanceOptions() & 64) != 0)
            return super.createSDLSurface(context);

        // Vote on the game surface when SDL starts rendering or recreates it.
        // Android can choose any compatible multiple and retain its power policy.
        return new SDLSurface(context) {
            private float compatibleRate() {
                android.view.Display display = getDisplay();
                if (display == null) return 0f;
                android.view.Display.Mode current = display.getMode();
                float rate = current.getRefreshRate();
                if (rate >= 119f && rate <= 122f) return rate;
                for (android.view.Display.Mode mode : display.getSupportedModes()) {
                    float hz = mode.getRefreshRate();
                    if (hz >= 119f && hz <= 122f &&
                            mode.getPhysicalWidth() == current.getPhysicalWidth() &&
                            mode.getPhysicalHeight() == current.getPhysicalHeight()) return hz;
                }
                return 0f;
            }

            private void vote(float rate) {
                Surface surface = getNativeSurface();
                if (surface == null || !surface.isValid()) return;
                try {
                    if (rate > 0 && steadyRate) {
                        float compatible = compatibleRate();
                        if (compatible > 0) rate = compatible;
                    }
                    if (Build.VERSION.SDK_INT >= 31)
                        surface.setFrameRate(rate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT,
                                Surface.CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS);
                    else
                        surface.setFrameRate(rate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
                    if (steadyRate) nativeCadenceVote(rate);
                } catch (RuntimeException error) {
                    android.util.Log.w("TLS", "Display frame rate hint unavailable", error);
                }
            }

            @Override public void handleResume() {
                super.handleResume();
                renewRate = () -> vote(60000f / 1001f);
                renewRate.run();
            }

            @Override public void handlePause() {
                renewRate = null;
                vote(0f);
                super.handlePause();
            }
        };
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (benchmarkId() != 0) {
            beginBenchmark();
        } else if (isDiagnostic()) panel();
        else if (!mBrokenLibraries && getPackageName().endsWith(".portable")) {
            playSession = BuildVariant.DEVICE && gameLibrary != null;
            if (playSession && Build.VERSION.SDK_INT >= 33)
                getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                        android.window.OnBackInvokedDispatcher.PRIORITY_OVERLAY, this::onBackPressed);
            applyControls();
        }
    }

    private void applyControls() {
        nativeControllerSwaps(getIntent().getBooleanExtra(TouchOverlay.SWAP_AB, false),
                getIntent().getBooleanExtra(TouchOverlay.SWAP_XY, false));
        if (getIntent().getIntExtra(TouchOverlay.MODE, TouchOverlay.AUTO) == TouchOverlay.OFF) return;
        touch = new TouchOverlay(this, getIntent(), false, (p, clear) ->
                nativeTouch(p.buttons, p.left.dx, p.left.dy, p.right.dx, p.right.dy, clear));
        if (playSession) touch.onPauseTap(this::pausePlay);
        addContentView(touch, new ViewGroup.LayoutParams(-1, -1));
    }

    private static void detach(View v) {
        if (v != null && v.getParent() instanceof ViewGroup) ((ViewGroup)v.getParent()).removeView(v);
    }

    // Invoked from SDL for Home or L3 + R3. Never toggle on a delayed callback.
    public void showPauseMenu(String ignored) { runOnUiThread(this::pausePlay); }

    private void pausePlay() {
        if (!playSession || pauseMenu != null || isFinishing() || isDestroyed()) return;
        pauseKey.clear();
        nativePlayPaused(true);
        cancelTrace();
        // Removing the live pad cancels all pointers, even if another finger
        // is still on a stick. The menu preview has no link to native input.
        detach(touch);
        touch = null;
        if (performanceStrip != null) performanceStrip.setVisibility(View.GONE);
        if (shaderStatus != null) shaderStatus.setVisibility(View.INVISIBLE);
        pauseMenu = new PauseMenu(this, getIntent(), this::resumePlay, this::finish, this::controlsChanged);
        addContentView(pauseMenu, new ViewGroup.LayoutParams(-1, -1));
        pauseMenu.open(pauseStickHeld);
    }

    private void resumePlay() {
        if (pauseMenu == null || isFinishing() || isDestroyed()) return;
        detach(pauseMenu);
        pauseMenu = null;
        applyControls(); // apply edits and rescan controllers after sleep/disconnect
        if (mSurface != null) mSurface.requestFocus();
        if (performanceStrip != null) {
            performanceStrip.setVisibility(View.VISIBLE);
            performanceStrip.bringToFront();
        }
        if (shaderStatus != null) revealShaders.run();
        nativePlayPaused(false);
    }

    private void controlsChanged() {
        // The launcher owns SharedPreferences. Return only control settings
        // when the user explicitly leaves the separate :game process.
        Intent current = getIntent();
        setResult(RESULT_OK, new Intent()
                .putExtra(TouchOverlay.MODE, current.getIntExtra(TouchOverlay.MODE, TouchOverlay.AUTO))
                .putExtra(TouchOverlay.SIZE, current.getIntExtra(TouchOverlay.SIZE, 100))
                .putExtra(TouchOverlay.OPACITY, current.getIntExtra(TouchOverlay.OPACITY, 60))
                .putExtra(TouchOverlay.HAPTICS, current.getBooleanExtra(TouchOverlay.HAPTICS, true))
                .putExtra(TouchOverlay.SWAP_AB, current.getBooleanExtra(TouchOverlay.SWAP_AB, false))
                .putExtra(TouchOverlay.SWAP_XY, current.getBooleanExtra(TouchOverlay.SWAP_XY, false)));
    }

    // A benchmark is launched only in the private :game process. SDL's
    // onDestroy shuts it down between passes, just as it does on normal exit.
    public int benchmarkId() {
        return getIntent().hasExtra("benchmark") ? getIntent().getIntExtra("benchmark", -1) : 0;
    }
    private static native int nativeBenchmarkPhase();
    private static final String[] PHASE = {"Preparing", "New game", "Finding scene", "Cutscene",
            "Fast-forward test", "Returning to play", "Gameplay", "Finishing", "Incomplete"};
    private TextView benchmarkStatus;
    private long benchmarkDeadline;
    private int lastPhase = -1;

    private void endBenchmark(int result, String reason) {
        if (isFinishing() || isDestroyed()) return;
        if (benchmarkStatus != null) benchmarkStatus.removeCallbacks(benchmarkPoll);
        setResult(result, new android.content.Intent().putExtra("reason", reason));
        finish();
    }
    private final Runnable benchmarkPoll = new Runnable() {
        public void run() {
            if (isFinishing() || isDestroyed()) return;
            int phase = nativeBenchmarkPhase();
            if (phase < 0 || phase >= PHASE.length) phase = 8;
            if (phase != lastPhase) {
                lastPhase = phase;
                benchmarkStatus.setText(getIntent().getStringExtra("label") + "   ·   " + PHASE[phase]);
            }
            if (phase >= 7) {
                // Let pending display timestamps arrive before SDL releases
                // the surface. The end marker already closed the sample.
                final boolean done = phase == 7;
                benchmarkStatus.postDelayed(() -> endBenchmark(RESULT_OK,
                        done ? "Complete" : "Route incomplete"), 800);
            } else if (SystemClock.elapsedRealtime() >= benchmarkDeadline) {
                endBenchmark(RESULT_OK, "Time limit");
            } else benchmarkStatus.postDelayed(this, 350);
        }
    };

    private void beginBenchmark() {
        if (mBrokenLibraries || benchmarkId() < 10 || !getPackageName().endsWith(".portable")) {
            endBenchmark(RESULT_CANCELED, "Startup failed");
            return;
        }
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_OVERLAY,
                    () -> endBenchmark(RESULT_CANCELED, "Stopped"));
        benchmarkDeadline = SystemClock.elapsedRealtime() + 450000L;
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setBackgroundColor(0xc4091722);
        benchmarkStatus = label(row, 13, 0xffccf7ed, "");
        benchmarkStatus.setPadding(dp(14), 0, dp(10), 0);
        Button stop = new Button(this);
        stop.setText("Stop suite");
        stop.setAllCaps(false);
        stop.setOnClickListener(v -> endBenchmark(RESULT_CANCELED, "Stopped"));
        row.addView(stop);
        addContentView(row, new android.widget.FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL));
        benchmarkStatus.post(benchmarkPoll);
    }

    @Override public void onBackPressed() {
        if (benchmarkStatus != null) endBenchmark(RESULT_CANCELED, "Stopped");
        else if (pauseMenu != null) pauseMenu.back();
        else if (playSession) pausePlay();
        else super.onBackPressed();
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        if (!focused) pauseKey.clear();
        if (!focused && touch != null) touch.reset();
        super.onWindowFocusChanged(focused);
    }

    @Override protected void onPause() {
        if (benchmarkStatus != null && !isFinishing()) endBenchmark(RESULT_CANCELED, "Interrupted");
        // A system interruption is an open request, never a resume request.
        // Keep the same screen on wake, including an open confirmation.
        if (playSession) pausePlay();
        cancelTrace();
        if (touch != null) touch.reset();
        super.onPause();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (benchmarkStatus != null && (event.getKeyCode() == KeyEvent.KEYCODE_BACK ||
                event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B)) {
            if (event.getAction() == KeyEvent.ACTION_UP) endBenchmark(RESULT_CANCELED, "Stopped");
            return true;
        }
        if (playSession) {
            int code = event.getKeyCode();
            if (pauseMenu != null) {
                // A key may have gone down on SDL's surface before the
                // overlay took focus. Forward releases only, never menu presses.
                if (event.getAction() == KeyEvent.ACTION_UP && mSurface != null &&
                        code != KeyEvent.KEYCODE_BACK && code != KeyEvent.KEYCODE_ESCAPE &&
                        code != KeyEvent.KEYCODE_BUTTON_MODE && !event.isSystem())
                    mSurface.onKey(mSurface, code, event);
                if (pauseMenu.handleKey(event) || !event.isSystem()) return true;
            } else if (code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_ESCAPE ||
                       code == KeyEvent.KEYCODE_BUTTON_MODE) {
                if (event.getAction() == KeyEvent.ACTION_DOWN)
                    pauseKey.down(code, event.getDownTime(), event.getRepeatCount());
                else if (event.getAction() == KeyEvent.ACTION_UP &&
                        pauseKey.up(code, event.getDownTime(), event.isCanceled())) pausePlay();
                return true;
            }
        }
        if (touch != null && event.getAction() == KeyEvent.ACTION_DOWN
                && (KeyEvent.isGamepadButton(event.getKeyCode()) || event.isFromSource(InputDevice.SOURCE_GAMEPAD)))
            touch.physicalInput();
        return super.dispatchKeyEvent(event);
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (playSession && event.isFromSource(InputDevice.SOURCE_JOYSTICK))
            pauseStickHeld = PauseMenu.deflected(event);
        if (pauseMenu != null && event.isFromSource(InputDevice.SOURCE_JOYSTICK)) {
            // Keep SDL's axis state current. The native release filter masks
            // every held direction until neutral, independently per stick.
            if (mSurface != null) mSurface.dispatchGenericMotionEvent(event);
            pauseMenu.handleMotion(event);
            return true;
        }
        if (touch != null && event.isFromSource(InputDevice.SOURCE_JOYSTICK)
                && (Math.abs(event.getX()) > .45f || Math.abs(event.getY()) > .45f
                || Math.abs(event.getAxisValue(MotionEvent.AXIS_Z)) > .45f
                || Math.abs(event.getAxisValue(MotionEvent.AXIS_RZ)) > .45f))
            touch.physicalInput();
        return super.dispatchGenericMotionEvent(event);
    }

    public boolean isDiagnostic() {
        return getPackageName().endsWith(".probe") ||
                (getPackageName().endsWith(".portable") && getIntent().getBooleanExtra("probe", false));
    }

    @Override protected void onDestroy() {
        clearShaderProgress();
        cancelTrace();
        super.onDestroy();
        if (saveLock != null) {
            try { saveLock.close(); }
            catch (java.io.IOException ignored) { /* The game process exits below. */ }
            saveLock = null;
        }
        // Only the dedicated SDL process owns the CPU and renderer globals.
        // Start clean after returning to the importer, even after a failed probe.
        if (isFinishing() && getPackageName().endsWith(".portable")) System.exit(0);
    }

    public int graphicsOptions() {
        return getIntent().getIntExtra("graphics", 0);
    }

    public int audioMode() {
        if (!BuildVariant.DEVICE) return 2;
        int mode = getIntent().getIntExtra(AUDIO_MODE, 0);
        return mode >= 0 && mode <= 2 ? mode : 0;
    }

    public int gameLanguage() {
        return getIntent().getIntExtra(GAME_LANGUAGE, 0);
    }

    public int recordShadows() {
        return getIntent().getBooleanExtra("recordShadows", false) ? 1 : 0;
    }

    public int performanceOptions() {
        return getIntent().getIntExtra("performance", 7);
    }

    private void updatePerf() {
        if (fps == null) return;
        String mode = COLOR_MODES[colorMode];
        if (choosing) fps.setText("Tap the affected spot  ·  Tap here to cancel");
        else if (tracing) fps.setText("Tracing pixel…  ·  " + mode);
        else fps.setText(lastSample + "  ·  " + mode);
    }

    private void cancelTrace() {
        if (fps == null) return;
        fps.removeCallbacks(stopChoosing);
        fps.removeCallbacks(pollTrace);
        choosing = tracing = traceGesture = false;
        if (touch != null) touch.setVisibility(android.view.View.VISIBLE);
        updatePerf();
    }

    private final Runnable stopChoosing = this::cancelTrace;
    private final Runnable pollTrace = new Runnable() {
        @Override public void run() {
            if (!tracing || isFinishing() || isDestroyed()) return;
            final String result = nativeTraceReport();
            if (result == null || result.isEmpty()) {
                if (SystemClock.uptimeMillis() < traceDeadline) {
                    fps.postDelayed(this, 150);
                    return;
                }
                cancelTrace();
                Toast.makeText(MainActivity.this, "Trace timed out. Try again during gameplay.", Toast.LENGTH_SHORT).show();
                return;
            }
            cancelTrace();
            AlertDialog dialog = new AlertDialog.Builder(MainActivity.this)
                    .setTitle("Pixel trace  ·  " + COLOR_MODES[colorMode])
                    .setMessage(result)
                    .setNegativeButton("Close", null)
                    .setPositiveButton("Copy", (d, which) -> {
                        ClipboardManager cb = (ClipboardManager)getSystemService(CLIPBOARD_SERVICE);
                        cb.setPrimaryClip(ClipData.newPlainText("Pixel trace", Build.MODEL + " / API "
                                + Build.VERSION.SDK_INT + " / " + COLOR_MODES[colorMode] + "\n" + result));
                        if (Build.VERSION.SDK_INT < 33)
                            Toast.makeText(MainActivity.this, "Copied", Toast.LENGTH_SHORT).show();
                    }).show();
            TextView body = dialog.findViewById(android.R.id.message);
            if (body != null) {
                body.setTypeface(Typeface.MONOSPACE);
                body.setTextSize(13);
                body.setTextIsSelectable(true);
            }
        }
    };

    // Let the long press finish normally. Intercept just the next complete
    // gesture, even if the target is underneath a virtual stick or button.
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN && choosing) {
            traceGesture = true;
            fps.removeCallbacks(stopChoosing);
        }
        if (!traceGesture) return super.dispatchTouchEvent(e);
        if (action == MotionEvent.ACTION_CANCEL) cancelTrace();
        else if (action == MotionEvent.ACTION_UP) {
            traceGesture = false;
            int[] pos = new int[2];
            fps.getLocationOnScreen(pos);
            Rect cancel = new Rect(pos[0], pos[1], pos[0] + fps.getWidth(), pos[1] + fps.getHeight());
            if (mSurface == null || cancel.contains((int)e.getRawX(), (int)e.getRawY())) {
                cancelTrace();
                return true;
            }
            // The surface can have a different origin and size from the window.
            // Match picture_rect's centred widescreen TV in top-down coordinates.
            mSurface.getLocationOnScreen(pos);
            int w = mSurface.getWidth(), h = mSurface.getHeight();
            float width = Math.min(w, h * (16f / 9)), height = width * (9f / 16);
            float x = (e.getRawX() - pos[0] - (w - width) * .5f) / width;
            float y = (e.getRawY() - pos[1] - (h - height) * .5f) / height;
            if (!(x >= 0 && x < 1 && y >= 0 && y < 1)) {
                Toast.makeText(this, "Tap inside the game picture", Toast.LENGTH_SHORT).show();
                fps.postDelayed(stopChoosing, 10000);
                return true;
            }
            choosing = false;
            tracing = true;
            if (touch != null) touch.setVisibility(android.view.View.VISIBLE);
            updatePerf();
            traceDeadline = SystemClock.uptimeMillis() + 10000;
            nativeTracePoint(x, y);
            fps.postDelayed(pollTrace, 150);
        }
        return true;
    }

    // Smooth mode separates new output swaps from completed game frames.
    public void showPerf(final String sample) {
        runOnUiThread(() -> {
            if (details != null || pauseMenu != null || isFinishing() || isDestroyed() || (performanceOptions() & 4) == 0) return;
            if (fps == null) {
                colorMode = nativeColorMode(-1);
                fps = new TextView(this);
                fps.setTextSize(11);
                fps.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
                fps.setSingleLine(true);
                fps.setTextColor(0xffb2f4e4);
                fps.setPadding(dp(8), dp(3), dp(8), dp(3));
                android.graphics.drawable.GradientDrawable bg = new android.graphics.drawable.GradientDrawable();
                bg.setColor(0xb3091722);
                bg.setCornerRadius(dp(7));
                fps.setBackground(bg);
                fps.setOnClickListener(v -> {
                    if (choosing) cancelTrace();
                    else if (!tracing) {
                        colorMode = nativeColorMode((colorMode + 1) % COLOR_MODES.length);
                        updatePerf();
                    }
                });
                fps.setOnLongClickListener(v -> {
                    if (choosing || tracing) return true;
                    if (touch != null) {
                        touch.reset();
                        touch.setVisibility(android.view.View.INVISIBLE);
                    }
                    choosing = true;
                    fps.postDelayed(stopChoosing, 10000);
                    updatePerf();
                    return true;
                });
                android.widget.FrameLayout.LayoutParams lp = new android.widget.FrameLayout.LayoutParams(
                        -2, -2, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
                lp.bottomMargin = dp(10);
                boolean smooth = (graphicsOptions() & (8 | 1024)) == 8;
                if (smooth && getPackageName().endsWith(".portable") && !isDiagnostic()
                        && (performanceOptions() & (64 | 128 | 512)) == 0) {
                    LinearLayout strip = new LinearLayout(this);
                    strip.setGravity(Gravity.CENTER_VERTICAL);
                    strip.addView(fps, new LinearLayout.LayoutParams(-2, -2, 1f));
                    TextView mark = new TextView(this);
                    mark.setText("Mark");
                    final boolean recording = (performanceOptions() & 32768) != 0;
                    mark.setContentDescription(recording ? "Keep the last few seconds of game recording" :
                            "Mark this moment in the gameplay trace");
                    mark.setGravity(Gravity.CENTER);
                    mark.setSingleLine(true);
                    mark.setTextSize(12);
                    mark.setTypeface(Typeface.DEFAULT_BOLD);
                    mark.setTextColor(0xffc7fff2);
                    android.graphics.drawable.GradientDrawable chip = new android.graphics.drawable.GradientDrawable();
                    chip.setColor(0xbf0d3c39);
                    chip.setStroke(dp(1), 0x9975d5be);
                    chip.setCornerRadius(dp(12));
                    mark.setBackground(chip);
                    Runnable reset = () -> mark.setText("Mark");
                    mark.setOnClickListener(v -> {
                        if (choosing || tracing) return;
                        nativeTraceMark();
                        if (recording) {
                            mark.setText("Clip set");
                            mark.setSelected(true);
                            mark.setEnabled(false);
                            mark.setContentDescription("Recording marked. Keep playing for another second.");
                            return;
                        }
                        mark.setText("Marked");
                        mark.removeCallbacks(reset);
                        mark.postDelayed(reset, 1000);
                    });
                    LinearLayout.LayoutParams button = new LinearLayout.LayoutParams(dp(68), dp(36));
                    button.leftMargin = dp(6);
                    strip.addView(mark, button);
                    performanceStrip = strip;
                    addContentView(strip, lp);
                } else {
                    performanceStrip = fps;
                    addContentView(fps, lp);
                }
            }
            lastSample = sample;
            updatePerf();
        });
    }

    // Called on the native SDL thread.
    public void showReport(final String text) {
        runOnUiThread(() -> {
            if (benchmarkStatus != null) {
                endBenchmark(RESULT_CANCELED, "Runtime unavailable");
                return;
            }
            panel();
            details.setText(text);
            boolean fail = text.contains("FAIL   ");
            boolean warn = text.contains("WARN   ");
            status.setText(fail ? "Check failed" : warn ? "Completed with warnings" : "Runtime checks passed");
            status.setTextColor(fail || warn ? 0xffffbf80 : 0xfff6f2e8);
        });
    }

    public void showPad(final String text) {
        runOnUiThread(() -> { if (pad != null) pad.setText(text); });
    }
}

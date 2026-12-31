package org.laststory.nativeport;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.Arrays;

/** The launcher stays alive when the separate SDL process exits. */
public final class ImportActivity extends Activity {
    static final String VERSION = "0.5.2";
    // US disc text, in the order accepted by tls_game_language().
    private static final String[] GAME_LANGUAGES = {"English", "Français", "Español"};
    private static final String VOICE_OPTION = "Japanese voices";
    private static final String HD_OPTION = "HD textures";
    private static final int PICK_FOLDER = 61, PICK_RVZ = 62, EXPORT_BUILD = 63,
            EXPORT_TIMINGS = 64, EXPORT_SCENES = 65, BACKUP_SAVES = 66, RESTORE_SAVES = 67,
            PLAY_SESSION = 68, EXPORT_NOTICES = 69, PICK_UNDUB = 70, PICK_TEXTURES = 71,
            EXPORT_SHADOW = 72;
    private static final int INK = 0xff0c1822, PAPER = 0xfffff4d9, SOFT = 0xffaac2cd;
    private static final int MINT = 0xff97ebe0, GOLD = 0xffe6c682;
    private static final int MATCH = ViewGroup.LayoutParams.MATCH_PARENT;
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;
    private static final int DEFAULT_PERF = 3 | (BuildVariant.STATIC ? 0 : TraceArchive.DISABLED);
    // Launch selector only. Never persisted or passed as a performance flag.
    private static final int RECORD_SHADOWS = -1;
    private static final int DISABLE_SHADOW_MOTION = 1 << 22;
    private static final int DISABLE_SMOOTH49 = 1 << 23;

    private GameImport task;
    private GameImport.Status displayed;
    private enum Page { HOME, SETTINGS, ADVANCED }
    private Page page = Page.HOME;
    private ScrollView scroll;
    private LinearLayout home, options, tools, navigation;
    private TextView pageTitle;
    private Button back;
    private TextView edition, stage, description, note;
    private ProgressBar progress;
    private Button play, settings, saves, benchmark, rvz, folder, retry, copyLog, controls, graphics,
            audio, language, voices, textures, files, advanced, performance, lastPerformance, saveShadow;
    private int touchMode;
    private long traceSession;
    private boolean picking, active, launching, readingReport;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        picking = saved != null && saved.getBoolean("picking");
        if (saved != null) {
            traceSession = saved.getLong("traceSession");
            int savedPage = saved.getInt("page");
            if (savedPage >= 0 && savedPage < Page.values().length) page = Page.values()[savedPage];
        }
        initialisePerformance();
        task = GameImport.get(this);
        buildScreen();
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::handleBack);
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putBoolean("picking", picking);
        out.putInt("page", page.ordinal());
        if (picking) out.putLong("traceSession", traceSession);
    }

    @Override protected void onStart() {
        super.onStart();
        active = true;
        refresh();
    }

    @Override protected void onResume() {
        super.onResume();
        launching = false;
        touchMode = getSharedPreferences(TouchOverlay.PREFS, MODE_PRIVATE).getInt(TouchOverlay.MODE, TouchOverlay.AUTO);
        if (touchMode < 0 || touchMode >= ControlsActivity.MODES.length) touchMode = TouchOverlay.AUTO;
        updateEdition();
        refresh();
    }

    @Override protected void onStop() {
        active = false;
        stage.removeCallbacks(poll);
        super.onStop();
    }

    private final Runnable poll = this::refresh;

    private void updateEdition() {
        boolean hybrid = !BuildVariant.STATIC || (performanceOptions() & 8) != 0;
        edition.setText("UNOFFICIAL PORT   /   " + VERSION +
                (BuildVariant.DEVICE ? "" : hybrid ? "   /   HYBRID" : "   /   STATIC"));
    }

    private void navigate(Page next, Button focus) {
        page = next;
        navigation.setVisibility(page == Page.HOME ? View.GONE : View.VISIBLE);
        if (page != Page.HOME) {
            boolean inTools = page == Page.ADVANCED;
            pageTitle.setText(inTools ? "Advanced" : "Settings");
            back.setContentDescription(inTools ? "Back to Settings" : "Back to home");
            back.setNextFocusDownId((inTools ? performance : graphics).getId());
        }
        home.setVisibility(page == Page.HOME ? View.VISIBLE : View.GONE);
        options.setVisibility(page == Page.SETTINGS ? View.VISIBLE : View.GONE);
        tools.setVisibility(page == Page.ADVANCED ? View.VISIBLE : View.GONE);
        scroll.scrollTo(0, 0);
        focus.requestFocus();
    }

    private Button defaultAction() {
        if (page == Page.ADVANCED) return performance;
        if (page == Page.SETTINGS) return graphics;
        return displayed.ready ? play : displayed.stage == GameImport.Stage.RETRY ? retry : rvz;
    }

    private void refresh() {
        stage.removeCallbacks(poll);
        GameImport.Status s = task.status();
        if (s != displayed) {
            boolean focus = displayed == null || displayed.busy != s.busy ||
                    displayed.ready != s.ready || displayed.stage != s.stage;
            displayed = s;
            boolean retrying = s.stage == GameImport.Stage.RETRY;
            if (s.importing) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            stage.setTextColor(!s.busy && s.message != null ? GOLD : MINT);
            String step = s.compiling ? "COMPILING" : "IMPORTING";
            stage.setText(s.importing ? step + (s.percent < 0 ? "" : "   /   " + s.percent + "%")
                    : s.busy ? "LOCAL STORAGE" : retrying ? "COMPILATION INCOMPLETE"
                    : s.ready ? "READY   /   US EDITION" : "US WII EDITION   /   SLSEXJ");
            if (s.message != null) description.setText(s.message);
            else if (!s.ready) description.setText(BuildVariant.DEVICE
                    ? "Choose your own US Wii disc image (.rvz) or extracted game folder. WiiKit compiles ARM64 code on this device during import."
                    : "Import your own US Wii disc image (.rvz) or extracted game folder. You only need to do this once.");
            note.setText(retrying ? "Retry from your installed files without importing again."
                    : s.stage == GameImport.Stage.REPAIRING ? "Updating from installed files. Keep the app open. If interrupted, choose Retry compilation."
                    : s.compiling ? "Keep this app open. Compilation can take several minutes."
                    : s.importing ? "Keep this app open. Your original files stay unchanged."
                    : s.busy ? "" : s.ready ? "Saves are stored on this device."
                    : installSpace());
            progress.setVisibility(s.busy ? View.VISIBLE : View.GONE);
            progress.setIndeterminate(s.percent < 0);
            if (s.percent >= 0) progress.setProgress(s.percent);
            settings.setVisibility(s.busy ? View.GONE : View.VISIBLE);
            saves.setVisibility(s.ready ? View.VISIBLE : View.GONE);
            voices.setVisibility(s.ready ? View.VISIBLE : View.GONE);
            textures.setVisibility(s.ready ? View.VISIBLE : View.GONE);
            files.setVisibility(s.ready || (BuildVariant.DEVICE && retrying) ? View.VISIBLE : View.GONE);
            files.setText(retrying ? "Recompile on device" : "Game files");
            benchmark.setVisibility(BuildVariant.STATIC && s.ready ? View.VISIBLE : View.GONE);
            benchmark.setEnabled(!s.busy && !readingReport);
            play.setVisibility(s.ready ? View.VISIBLE : View.GONE);
            lastPerformance.setVisibility(s.ready ? View.VISIBLE : View.GONE);
            saveShadow.setVisibility(s.ready ? View.VISIBLE : View.GONE);
            rvz.setVisibility(s.ready ? View.GONE : View.VISIBLE);
            folder.setVisibility(s.ready || s.importing ? View.GONE : View.VISIBLE);
            retry.setVisibility(retrying ? View.VISIBLE : View.GONE);
            rvz.setText(s.compiling ? "Cancel compilation" : s.importing ? "Cancel import" : "Choose RVZ");
            if (focus) style(rvz, !s.ready && !s.busy && !retrying);
            rvz.setEnabled(!s.busy || s.importing);
            folder.setEnabled(!s.busy);
            copyLog.setEnabled(!s.busy && !readingReport);
            controls.setEnabled(!s.busy);
            graphics.setEnabled(!s.busy);
            if (audio != null) audio.setEnabled(!s.busy);
            language.setEnabled(!s.busy);
            performance.setEnabled(!s.busy);
            lastPerformance.setEnabled(!s.busy && !readingReport);
            saveShadow.setEnabled(!s.busy && !readingReport);
            if (focus) {
                if (s.busy) page = Page.HOME;
                navigate(page, defaultAction());
            }
        }
        language.setText("Game language  ·  " + GAME_LANGUAGES[savedGameLanguage()]);
        // A pause-menu edit can change this summary without changing the installation.
        if (s.ready) {
            GraphicsOptions g = GraphicsSettings.read(this);
            boolean japanese = task.useUndub();
            voices.setText(!task.hasUndub() ? VOICE_OPTION : japanese
                    ? "Japanese voices  ·  On" : "Japanese voices  ·  Off");
            textures.setText(!task.hasTextures() ? HD_OPTION : task.useTextures()
                    ? "HD textures  ·  On" : "HD textures  ·  Off");
            String summary = GraphicsOptions.SCALE[g.scale] + (g.smooth ? "  ·  Smooth 60" : "  ·  Original 30")
                    + "  ·  Touch " + ControlsActivity.MODES[touchMode] + (japanese ? "  ·  Japanese voices" : "");
            if (s.message == null) description.setText(summary);
            note.setText(s.message == null ? "Pause with Android Back or press both sticks in together." : summary);
        }
        if (active && s.busy) stage.postDelayed(poll, 250);
    }

    private String installSpace() {
        long available = getFilesDir().getUsableSpace();
        String need = BuildVariant.DEVICE ? "6 GB" : "5 GB";
        String free = available > 0 ? android.text.format.Formatter.formatFileSize(this, available)
                + " free on this device. " : "";
        return free + "Allow about " + need + " for installation.";
    }

    private void gameFiles() {
        GameImport.Status status = task.status();
        if (picking || launching || readingReport || status.busy) return;
        if (BuildVariant.DEVICE && status.stage == GameImport.Stage.RETRY) {
            rebuild();
            return;
        }
        if (!status.ready) return;
        String[] labels = {"Choose RVZ", "Choose folder",
                BuildVariant.DEVICE ? "Recompile on device" : "Export static build inputs"};
        menu("Game files  ·  US edition", BuildVariant.STATIC && !BuildVariant.DEVICE
                ? Arrays.copyOf(labels, 2) : labels, new Runnable[]{() -> selectSource(true),
                () -> selectSource(false), BuildVariant.DEVICE ? this::rebuild : this::exportInputs});
    }

    private void help() {
        showAlert(new AlertDialog.Builder(this).setTitle("The Last Story Native  ·  " + VERSION)
                .setMessage("Pause with Android Back, swipe from the screen edge or click both sticks together. Back again resumes play.\n\n"
                        + "Use the D-pad to move, A to choose and B to go back in these menus. "
                        + "In game, Start is + and Select is −. Auto hides touch controls when a controller connects.\n\n"
                        + "Save in the game first. Back up saves in Manage saves before uninstalling. "
                        + "Use Settings → Advanced for diagnostics and reports.\n\n"
                        + "Unofficial Android port of thebradshaw/laststory-native by Vibe Slop Studios and contributors. Requires your own US Wii copy. Modified for Android on 30 December 2026. GPLv3. See Save licences for full notices.")
                .setNegativeButton("Close", null)
                .setPositiveButton("Save licences", (d, which) -> exportNotices()));
    }

    // Save the full notices without laying out over a megabyte of text in a dialog.
    private void exportNotices() {
        if (picking || launching) return;
        picking = true;
        try {
            startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE).setType("text/plain")
                    .putExtra(Intent.EXTRA_TITLE, "TLS-licences.txt"), EXPORT_NOTICES);
        } catch (ActivityNotFoundException | SecurityException e) {
            picking = false;
            toast("Enable Android’s system file picker and try again.");
        }
    }

    private void saveNotices(android.net.Uri uri) {
        if (!"content".equals(uri.getScheme())) { toast("Choose a document through Android’s file picker."); return; }
        new Thread(() -> {
            try (java.io.OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
                if (out == null) throw new IOException();
                byte[] buffer = new byte[16384];
                for (String file : new String[]{"notices.txt", "rvz-licenses.txt"}) {
                    try (InputStream in = getAssets().open(file)) {
                        int count;
                        while ((count = in.read(buffer)) != -1) out.write(buffer, 0, count);
                    }
                    out.write('\n');
                }
            } catch (IOException | SecurityException e) {
                runOnUiThread(() -> toast("Could not save licences."));
                return;
            }
            runOnUiThread(() -> toast("Licences saved."));
        }, "TLS licence export").start();
    }

    private void menu(String title, String[] labels, Runnable[] actions) {
        showAlert(new AlertDialog.Builder(this).setTitle(title)
                .setItems(labels, (d, i) -> actions[i].run())
                .setNegativeButton("Close", null));
    }

    static KeyEvent confirmKey(KeyEvent event) {
        return new KeyEvent(event.getDownTime(), event.getEventTime(), event.getAction(),
                KeyEvent.KEYCODE_DPAD_CENTER, event.getRepeatCount(), event.getMetaState(),
                event.getDeviceId(), event.getScanCode(), event.getFlags(), event.getSource());
    }

    // Route face buttons through the same list/button logic as a D-pad centre press.
    // In confirmation dialogs the safe action always has initial focus.
    static void showAlert(AlertDialog.Builder builder) {
        AlertDialog alert = builder.create();
        alert.setOnKeyListener((dialog, key, event) -> {
            if (key == KeyEvent.KEYCODE_BUTTON_B) {
                if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) alert.cancel();
                return true;
            }
            if (key != KeyEvent.KEYCODE_BUTTON_A && key != KeyEvent.KEYCODE_BUTTON_START) return false;
            if (alert.getCurrentFocus() == null) {
                if (alert.getListView() != null) alert.getListView().requestFocusFromTouch();
                else alert.getButton(AlertDialog.BUTTON_NEGATIVE).requestFocusFromTouch();
            }
            alert.dispatchKeyEvent(confirmKey(event));
            return true;
        });
        alert.show();
        if (alert.getListView() != null) {
            alert.getListView().requestFocus();
            alert.getListView().setSelection(Math.max(0, alert.getListView().getCheckedItemPosition()));
        } else alert.getButton(AlertDialog.BUTTON_NEGATIVE).requestFocus();
    }

    private void rebuild() {
        if (!BuildVariant.DEVICE || picking || launching || task.status().busy) return;
        showAlert(new AlertDialog.Builder(this).setTitle("Recompile on device?")
                .setMessage("This forces a full compile and replaces the ARM64 cache. Normal updates use the cache automatically. "
                        + "Your saves and shader cache will stay in place.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Recompile", (d, i) -> { task.rebuild(); refresh(); }));
    }

    private void manageSaves() {
        String[] labels = {"Back up saves", "Restore from backup", "Undo last restore"};
        // SaveArchive still validates and locks the contents before any change.
        String[] previous = new File(getFilesDir(), "save-previous").list();
        menu("Manage saves", previous != null && previous.length > 0 ? labels : Arrays.copyOf(labels, 2),
                new Runnable[]{() -> pickSaves(true), () -> pickSaves(false), () -> confirmRestore(null)});
    }

    private void pickSaves(boolean backup) {
        if (picking || launching || task.status().busy) return;
        Intent intent = new Intent(backup ? Intent.ACTION_CREATE_DOCUMENT : Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType(backup ? "application/octet-stream" : "*/*");
        if (backup) intent.putExtra(Intent.EXTRA_TITLE, "TLS-US-" + System.currentTimeMillis() + ".tlssave");
        picking = true;
        try {
            startActivityForResult(intent, backup ? BACKUP_SAVES : RESTORE_SAVES);
        } catch (ActivityNotFoundException | SecurityException error) {
            picking = false;
            toast("Enable Android’s system file picker and try again.");
        }
    }

    private void confirmRestore(android.net.Uri backup) {
        boolean undo = backup == null;
        showAlert(new AlertDialog.Builder(this).setTitle(undo ? "Undo last restore?" : "Replace all regular saves?")
                .setMessage(undo ? "This swaps all current saves with the previous set kept on this device. "
                        + "Progress since the restore will be set aside."
                        : "Use only your own US .tlssave backup. After checking the file, the app will replace "
                        + "all regular saves and keep one previous set for Undo. Back up first to keep a permanent copy.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton(undo ? "Undo" : "Restore", (dialog, which) -> {
                    if (undo) task.undoRestore();
                    else task.restoreSaves(backup);
                    refresh();
                }));
    }

    private void selectSource(boolean image) {
        if (picking || launching) return;
        GameImport.Status status = task.status();
        int request = image ? PICK_RVZ : PICK_FOLDER;
        if (status.importing) {
            String cancel = status.compiling ? "Cancel compilation" : "Cancel import";
            String detail = status.stage == GameImport.Stage.INITIAL || status.stage == GameImport.Stage.REPAIRING
                    ? "Your verified copy will stay installed. You can retry compilation later."
                    : status.stage == GameImport.Stage.REBUILDING
                    ? "Your previous ARM64 code and saves will stay in place."
                    : "The unfinished copy will be removed. Your original files stay unchanged.";
            showAlert(new AlertDialog.Builder(this).setTitle(cancel + "?")
                    .setMessage(detail)
                    .setNegativeButton("Continue", null)
                    .setPositiveButton(cancel, (dialog, which) -> task.cancel()));
        } else if (task.status().ready) {
            showAlert(new AlertDialog.Builder(this).setTitle("Replace installed files?")
                    .setMessage("Both copies must fit during import. Your saves will stay in place.")
                    .setNegativeButton("Back", null)
                    .setPositiveButton(image ? "Choose RVZ" : "Choose folder",
                            (dialog, which) -> openPicker(request)));
        } else if (!task.status().busy) {
            openPicker(request);
        }
    }

    private void exportInputs() {
        if (picking || launching || !task.status().ready || task.status().busy) return;
        showAlert(new AlertDialog.Builder(this).setTitle("Export static build inputs?")
                .setMessage("Save main.dol and LastWorld.sel from your installed copy in a private ZIP. "
                          + "These two files let a separate build compile the game code for ARM64. "
                          + "Exporting does not change this APK. Choose local storage and keep the ZIP private. "
                          + "It contains no saves, disc keys or media files.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Save ZIP", (dialog, which) ->
                        createZip(EXPORT_BUILD, "TLS-Static-Inputs.zip")));
    }

    private void exportTrace(TraceArchive trace) {
        if (picking || launching || task.status().busy) return;
        traceSession = trace.session;
        String name = "TLS-Trace-" + VERSION;
        String timingLabel = trace.motion || trace.weaponFrames > 0 ? "Without images" : "Timings only";
        AlertDialog.Builder dialog = new AlertDialog.Builder(this).setTitle("Export trace")
                .setMessage("Save recent frame timings, graphics settings, device model and Android API in a ZIP. "
                        + (trace.motion ? "The ZIP includes numerical motion samples for diagnosing interpolation. " : "")
                        + (trace.weaponFrames > 0 ? "Model poses and sampled coordinates are included even without images. "
                                + (trace.thumbnails ? "Thumbnails help identify the sword and hilt. " : "") : "")
                        + "No saves, audio, disc files or system screenshots. You choose where to save it."
                        + (trace.thumbnails ? "\n\nGame thumbnails may show in-game names and dialogue. "
                                + "Choose “" + timingLabel + "” to leave them out." : ""))
                .setNegativeButton("Cancel", null);
        if (trace.thumbnails) {
            dialog.setNeutralButton(timingLabel, (d, which) -> createZip(EXPORT_TIMINGS, name + ".zip"))
                    .setPositiveButton("With thumbnails", (d, which) -> createZip(EXPORT_SCENES, name + "-Visual.zip"));
        } else {
            dialog.setPositiveButton("Save ZIP", (d, which) -> createZip(EXPORT_TIMINGS, name + ".zip"));
        }
        showAlert(dialog);
    }

    private void saveShadowReplay() {
        if (readingReport || launching || picking || task.status().busy) return;
        setReadingReport(true);
        new Thread(() -> {
            ShadowArchive found = null;
            String message = "Could not read the shadow replay. Check device storage and try again.";
            try { found = ShadowArchive.inspect(getFilesDir()); }
            catch (ShadowArchive.Problem e) { message = e.getMessage(); }
            catch (IOException | SecurityException ignored) { /* Use the storage error above. */ }
            final ShadowArchive replay = found;
            final String error = message;
            runOnUiThread(() -> {
                if (isDestroyed() || isFinishing()) return;
                setReadingReport(false);
                if (!active || launching || picking || task.status().busy || page != Page.ADVANCED) return;
                String status = replay == null ? error : replay.updates == 1
                        ? "One shadow update is ready." : replay.updates + " shadow updates are ready.";
                if (replay != null && replay.skipped > 0)
                    status += " " + replay.skipped + " larger updates exceeded the recording limit.";
                AlertDialog.Builder dialog = new AlertDialog.Builder(this).setTitle("Shadow replay")
                        .setMessage(status + "\n\nPlay and record replaces the previous shadow replay. "
                                + "It enables Smooth 60 and shadow refinements for one session. "
                                + "Regular Play leaves the recorder off.\n\n"
                                + "Move with the shadow in view, then return to the launcher and save here. "
                                + "The ZIP contains up to 48 updates of numerical motion and drawing data. "
                                + "It excludes images, audio and saves. Nothing is sent automatically.")
                        .setNeutralButton("Play and record", (d, which) -> launch(false, null, RECORD_SHADOWS))
                        .setNegativeButton("Close", null);
                if (replay != null) dialog.setPositiveButton("Save ZIP", (d, which) -> {
                    traceSession = replay.session;
                    createZip(EXPORT_SHADOW, "TLS-Shadow-" + VERSION + ".zip");
                });
                showAlert(dialog);
            });
        }, "TLS shadow replay").start();
    }

    private void createZip(int request, String name) {
        if (picking || launching || task.status().busy) return;
        picking = true;
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip")
                .putExtra(Intent.EXTRA_TITLE, name);
        try {
            startActivityForResult(intent, request);
        } catch (ActivityNotFoundException | SecurityException error) {
            picking = false;
            toast("Enable Android’s system file picker and try again.");
        }
    }

    private void openPicker(int request) {
        picking = true;
        try {
            // RVZ has no universal Android MIME type. Native code checks
            // the actual container header before writing game content.
            Intent intent = request == PICK_RVZ
                    ? new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                    : new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            startActivityForResult(intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION), request);
        } catch (ActivityNotFoundException | SecurityException e) {
            picking = false;
            toast("Enable Android’s system file picker and try again.");
        }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == PLAY_SESSION) {
            // Only the launcher process writes settings. Never reset them for a failed launch.
            if (result == RESULT_OK && data != null) {
                SharedPreferences.Editor edit = getSharedPreferences(TouchOverlay.PREFS, MODE_PRIVATE).edit();
                int mode = data.getIntExtra(TouchOverlay.MODE, -1);
                int size = data.getIntExtra(TouchOverlay.SIZE, -1);
                int opacity = data.getIntExtra(TouchOverlay.OPACITY, -1);
                if (mode >= 0 && mode < ControlsActivity.MODES.length) edit.putInt(TouchOverlay.MODE, mode);
                if (size >= 85 && size <= 115) edit.putInt(TouchOverlay.SIZE, size);
                if (opacity >= 25 && opacity <= 100) edit.putInt(TouchOverlay.OPACITY, opacity);
                if (data.hasExtra(TouchOverlay.HAPTICS))
                    edit.putBoolean(TouchOverlay.HAPTICS, data.getBooleanExtra(TouchOverlay.HAPTICS, true));
                if (data.hasExtra(TouchOverlay.SWAP_AB))
                    edit.putBoolean(TouchOverlay.SWAP_AB, data.getBooleanExtra(TouchOverlay.SWAP_AB, false));
                if (data.hasExtra(TouchOverlay.SWAP_XY))
                    edit.putBoolean(TouchOverlay.SWAP_XY, data.getBooleanExtra(TouchOverlay.SWAP_XY, false));
                edit.apply();
            }
            return;
        }
        if (request == EXPORT_NOTICES) {
            picking = false;
            if (result == RESULT_OK && data != null && data.getData() != null) saveNotices(data.getData());
            return;
        }
        if (request == BACKUP_SAVES || request == RESTORE_SAVES || request == EXPORT_SHADOW) {
            picking = false;
            if (result == RESULT_OK && data != null && data.getData() != null) {
                if (!"content".equals(data.getData().getScheme())) {
                    toast("Choose a document through Android’s file picker.");
                    return;
                }
                if (request == EXPORT_SHADOW) task.exportShadow(data.getData(), traceSession);
                else if (request == BACKUP_SAVES) task.backupSaves(data.getData());
                else confirmRestore(data.getData());
                refresh();
            }
            return;
        }
        boolean trace = request == EXPORT_TIMINGS || request == EXPORT_SCENES;
        if (request != PICK_FOLDER && request != PICK_RVZ && request != PICK_UNDUB && request != PICK_TEXTURES
                && request != EXPORT_BUILD && !trace) return;
        picking = false;
        if (result == RESULT_OK && data != null && data.getData() != null) {
            if (trace) task.exportTrace(data.getData(), VERSION, traceSession, request == EXPORT_SCENES);
            else if (request == EXPORT_BUILD) task.exportInputs(data.getData());
            else if (request == PICK_UNDUB) task.importUndub(data.getData());
            else if (request == PICK_TEXTURES) task.importTextures(data.getData());
            else task.start(data.getData(), request == PICK_RVZ);
            refresh();
        }
    }

    private void launch(boolean probe) {
        launch(probe, null);
    }

    private static String native60Unavailable(GameImport.Status status, int performance) {
        if (!BuildVariant.STATIC) return "Native 60 requires the static build.";
        if (!status.ready || status.busy) return "Import the game before testing Native 60.";
        if ((performance & 8) != 0) return "To test Native 60, turn off hybrid mode in Performance.";
        return null;
    }

    private boolean launch(boolean probe, GraphicsOptions native60) {
        return launch(probe, native60, 0);
    }

    private boolean launch(boolean probe, GraphicsOptions native60, int capture) {
        GameImport.Status status = task.status();
        if (launching || picking || status.busy || (!probe && !status.ready)) return false;
        if (!probe && !task.ensureCache()) { refresh(); return false; }
        int perf = performanceOptions() & ~TraceArchive.WEAPON;
        boolean shadows = capture == RECORD_SHADOWS;
        if (shadows) perf &= ~(524288 | DISABLE_SHADOW_MOTION | DISABLE_SMOOTH49);
        else if (capture != 0) perf = TraceArchive.recordingOptions(perf, capture == TraceArchive.WEAPON);
        if (native60 != null && (probe || native60Unavailable(status, perf) != null)) return false;
        launching = true;
        try {
            if (!probe) {
                installKeys();
                // Clear even when capture is disabled so the next report cannot
                // offer the previous session’s data or thumbnails.
                TraceArchive.clearPrevious(getFilesDir());
            }
            // Native 60 replaces interpolation for this intent only. Never save the trial flag.
            int graphicsBits = native60 == null ? GraphicsSettings.read(this).encode()
                    : (native60.encode() & ~8) | 1024;
            if (capture != 0) graphicsBits |= 8;
            boolean regularPlay = !probe && native60 == null && (capture == 0 || shadows);
            Intent game = new Intent(this, MainActivity.class).putExtra("probe", probe)
                    .putExtra("recordShadows", shadows)
                    .putExtra(MainActivity.UNDUB, regularPlay && task.useUndub())
                    .putExtra(MainActivity.HD_TEXTURES, regularPlay && task.useTextures())
                    .putExtra("performance", native60 == null ? perf : perf | 4)
                    .putExtra(MainActivity.AUDIO_MODE, savedAudioMode(this))
                    .putExtra(MainActivity.GAME_LANGUAGE, savedGameLanguage())
                    .putExtra("graphics", graphicsBits);
            TouchOverlay.configure(this, game);
            if (regularPlay) startActivityForResult(game, PLAY_SESSION);
            else startActivity(game);
            return true;
        } catch (IOException | ActivityNotFoundException | SecurityException error) {
            launching = false;
            toast("Could not start the runtime. Check storage and retry.");
            return false;
        }
    }

    // The bundled text file is small. Keep any user changes across imports and updates.
    private void installKeys() throws IOException {
        File keys = new File(getFilesDir(), "keys.txt");
        if (keys.exists()) return;
        File temp = File.createTempFile("keys-", ".tmp", getFilesDir());
        try (InputStream in = getAssets().open("keys-confirm-a.txt")) {
            Files.copy(in, temp.toPath(), StandardCopyOption.REPLACE_EXISTING);
            Files.move(temp.toPath(), keys.toPath());
        } finally {
            temp.delete();
        }
    }

    private void graphicsSettings() {
        if (launching || picking || task.status().busy) return;
        new GraphicsSettings(this, this::refresh, native60Unavailable(task.status(), performanceOptions()),
                draft -> launch(false, draft)).show();
    }

    // The launcher owns preferences. Pass a snapshot to the separate game process.
    static int savedAudioMode(Activity launcher) {
        if (!BuildVariant.DEVICE) return 2;
        int mode = launcher.getSharedPreferences("runtime", MODE_PRIVATE).getInt(MainActivity.AUDIO_MODE, 0);
        return mode >= 0 && mode <= 2 ? mode : 0;
    }

    private int savedGameLanguage() {
        int index = getSharedPreferences("runtime", MODE_PRIVATE).getInt(MainActivity.GAME_LANGUAGE, 0);
        return index >= 0 && index < GAME_LANGUAGES.length ? index : 0;
    }

    private void languageSettings() {
        if (launching || picking || task.status().busy) return;
        showAlert(new AlertDialog.Builder(this).setTitle("Game text and subtitles")
                .setSingleChoiceItems(GAME_LANGUAGES, savedGameLanguage(), null)
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Save", (dialog, which) -> {
                    int index = ((AlertDialog) dialog).getListView().getCheckedItemPosition();
                    if (index < 0 || index >= GAME_LANGUAGES.length) return;
                    getSharedPreferences("runtime", MODE_PRIVATE).edit()
                            .putInt(MainActivity.GAME_LANGUAGE, index).apply();
                    refresh();
                    String choice = "Next game launch  ·  " + GAME_LANGUAGES[index];
                    if (index != 0 && task.useUndub()) choice += "\nThe voice patch may change some text.";
                    toast(choice);
                }));
    }

    private void audioSettings() {
        if (!BuildVariant.DEVICE || launching || picking || task.status().busy) return;
        String[] choices = {
                "Balanced\nRecommended for everyday play",
                "Compatibility\nTry this for crackling or screen recording",
                "Original\nLow latency with a smaller buffer"
        };
        showAlert(new AlertDialog.Builder(this).setTitle("Audio")
                .setSingleChoiceItems(choices, savedAudioMode(this), null)
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Save", (dialog, which) -> {
                    int mode = ((AlertDialog) dialog).getListView().getCheckedItemPosition();
                    if (mode >= 0 && mode < choices.length)
                        getSharedPreferences("runtime", MODE_PRIVATE).edit().putInt(MainActivity.AUDIO_MODE, mode).apply();
                }));
    }

    private void textureSettings() {
        GameImport.Status status = task.status();
        if (picking || launching || readingReport || status.busy || !status.ready) return;
        if (!task.hasTextures()) {
            chooseTextures(false);
            return;
        }
        boolean hd = task.useTextures();
        menu("HD textures\n" + task.textureSummary(), new String[]{hd ? "Use original textures" : "Enable HD textures",
                        "Replace pack…", "Remove pack…"},
                new Runnable[]{() -> { task.setTextures(!hd); refresh(); },
                        () -> chooseTextures(true), this::removeTextures});
    }

    private void chooseTextures(boolean replace) {
        showAlert(new AlertDialog.Builder(this)
                .setTitle(replace ? "Replace HD textures?" : "Add HD textures?")
                .setMessage("Choose an extracted Dolphin texture pack for The Last Story. "
                        + "The app looks in subfolders for tex1_*.dds files up to 4096 × 4096. PNG files are skipped.\n\n"
                        + "Allow space for a private copy of the pack. Large packs can take a while to import. "
                        + (replace ? "Your current pack stays in place until import succeeds. " : "")
                        + "HD textures turn on for regular Play. You can switch back here.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Choose folder", (dialog, which) -> openPicker(PICK_TEXTURES)));
    }

    private void removeTextures() {
        showAlert(new AlertDialog.Builder(this).setTitle("Remove HD textures?")
                .setMessage("This removes the app’s copy of the pack. Your original files, game and saves stay in place.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Remove", (dialog, which) -> { task.removeTextures(); refresh(); }));
    }

    private void voiceSettings() {
        GameImport.Status status = task.status();
        if (picking || launching || readingReport || status.busy || !status.ready) return;
        if (!task.hasUndub()) {
            chooseVoices(false);
            return;
        }
        boolean japanese = task.useUndub();
        menu(VOICE_OPTION, new String[]{japanese ? "Use English voices" : "Use Japanese voices",
                        "Replace patch…", "Remove patch…"},
                new Runnable[]{() -> { task.setUndub(!japanese); refresh(); },
                        () -> chooseVoices(true), this::removeVoices});
    }

    private void chooseVoices(boolean replace) {
        showAlert(new AlertDialog.Builder(this)
                .setTitle(replace ? "Replace Japanese voices?" : "Add Japanese voices?")
                .setMessage("Choose the unpacked UNDUB v1.2 folder or the undub folder prepared by PC SETUP. "
                        + "Allow about 2.5 GB of free internal storage.\n\n"
                        + (replace ? "Your current patch stays in place until the new import succeeds. " : "")
                        + "The patch also changes some game text. You can switch back to English voices here.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Choose folder", (dialog, which) -> openPicker(PICK_UNDUB)));
    }

    private void removeVoices() {
        showAlert(new AlertDialog.Builder(this).setTitle("Remove Japanese voices?")
                .setMessage("This removes the app’s copy of the patch and restores English voices. "
                        + "Your original files, game and saves stay in place.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Remove", (dialog, which) -> { task.removeUndub(); refresh(); }));
    }

    // Keep the implicit pre-0.23 settings on upgrades even for players who
    // never opened Performance. A new install starts without a debug overlay.
    private void initialisePerformance() {
        SharedPreferences prefs = getSharedPreferences("runtime", MODE_PRIVATE);
        if (prefs.contains("perf")) return;
        int bits = DEFAULT_PERF;
        try {
            PackageInfo app = getPackageManager().getPackageInfo(getPackageName(), 0);
            if (app.lastUpdateTime > app.firstInstallTime) bits = 7;
        } catch (PackageManager.NameNotFoundException ignored) { /* Use fresh defaults. */ }
        prefs.edit().putInt("perf", bits).apply();
    }

    private int performanceOptions() {
        int bits = getSharedPreferences("runtime", MODE_PRIVATE).getInt("perf", DEFAULT_PERF);
        return BuildVariant.STATIC && !BuildVariant.DEVICE ? bits : bits & ~8;
    }

    private void recordOptions() {
        if (!task.status().ready || task.status().busy) {
            toast("Import your game before recording.");
            return;
        }
        menu("Record one session", new String[]{"Weapon motion", "Visual glitch"},
                new Runnable[]{this::recordWeapon, this::recordGlitch});
    }

    private void recordWeapon() {
        showAlert(new AlertDialog.Builder(this).setTitle("Record weapon motion")
                .setMessage("Walk with the sword and hilt in view for at least four seconds. Tap Mark once, then keep moving for another second. The clip keeps about three seconds before the tap and half a second after it.\n\n"
                        + "Exit to Last performance → Export trace → With thumbnails. The next play replaces the trace.\n\n"
                        + "This run uses Smooth 60, Improved motion and dedicated frame timing. About 108 MiB on this device holds recent timings, poses and small game images. They may show names or dialogue. Recording can affect performance. Nothing is sent automatically.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Play and record", (d, w) -> launch(false, null, TraceArchive.WEAPON)));
    }

    private void recordGlitch() {
        showAlert(new AlertDialog.Builder(this).setTitle("Record a visual glitch")
                .setMessage("This run uses your saved resolution with Smooth 60, the dedicated presenter and frame timings. It replaces the previous trace.\n\n"
                        + "The game keeps up to 200 small images on this device. They can include dialogue and names. Recording may affect performance.\n\n"
                        + "Tap Mark just after a glitch. The first tap keeps the recent images, about half a second after the tap and the corresponding frame timings. Exit to Last performance and export with thumbnails.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Play and record", (d, w) -> launch(false, null, TraceArchive.ROLLING)));
    }

    private void performanceSettings() {
        String[] labels = {BuildVariant.STATIC ? "Allow JIT in hybrid mode" : "ARM64 acceleration (JIT)",
                "Direct graphics uploads", "Show FPS and render time", "Batch graphics calls",
                "Primitive restart\nGroup strips when multi-draw is unavailable · Requires Batch graphics calls",
                "Prepare shaders before play", "Compile new shaders in the background\nRequires Prepare shaders before play",
                "Improved motion interpolation\nSmooth 60 only · Turn off for 0.23 motion",
                "Interpolate character shadows\nRequires Improved motion interpolation",
                "Interpolation refinements\nRequires Improved motion interpolation · Turn off for 0.48 motion",
                "Even frame pacing (Smooth 60)",
                "Dedicated presentation thread\nSmooth 60 + even frame pacing only",
                "Adaptive frame pacing\nDedicated thread only",
                "Space out late frames\nAdaptive pacing only",
                "Reduce GPU stalls\nRequires late frame spacing",
                "Steady scene transitions\nRequires Reduce GPU stalls",
                "Adjust late midpoints\nRequires Steady scene transitions",
                "Protect short display deadlines\nAdaptive 60 Hz only",
                "Optimise scene changes\nReuse replay buffers and stream large textures with Direct graphics uploads",
                "Record frame timings and motion samples\nDedicated thread only · Replaced on next play",
                "Include game thumbnails\nRequires frame timings · May affect performance",
                "Use hybrid instead of static code"};
        if (!BuildVariant.STATIC || BuildVariant.DEVICE)
            labels = Arrays.copyOfRange(labels, BuildVariant.DEVICE ? 1 : 0, labels.length - 1);
        int[] masks = {1, 2, 4, 16, 1 << 21, 32, 262144, 524288, DISABLE_SHADOW_MOTION, DISABLE_SMOOTH49,
                64, 128, 256, 2048, 4096, 8192, 16384, 65536, 131072, TraceArchive.DISABLED, TraceArchive.THUMBNAILS, 8};
        // These bits disable features so older preferences get the new defaults.
        int inverted = 16 | (1 << 21) | 32 | 262144 | 524288 | DISABLE_SHADOW_MOTION | DISABLE_SMOOTH49
                | 64 | 128 | 256 | 2048 | 4096 | 8192 | 16384 | 65536 | 131072 | TraceArchive.DISABLED;
        final int first = BuildVariant.DEVICE ? 1 : 0;
        int options = performanceOptions() ^ inverted;
        boolean[] selected = new boolean[labels.length];
        for (int i = 0; i < selected.length; ++i) selected[i] = (options & masks[i + first]) != 0;
        showAlert(new AlertDialog.Builder(this).setTitle(BuildVariant.DEVICE ? "Performance  ·  On-device WiiKit"
                        : BuildVariant.STATIC ? "Performance  ·  Static build" : "Performance  ·  Hybrid build")
                .setMultiChoiceItems(labels, selected, (dialog, which, checked) -> selected[which] = checked)
                .setNeutralButton("Record…", (dialog, which) -> recordOptions())
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Save", (dialog, which) -> {
                    int result = options;
                    for (int i = 0; i < selected.length; ++i) {
                        if (selected[i]) result |= masks[i + first]; else result &= ~masks[i + first];
                    }
                    getSharedPreferences("runtime", MODE_PRIVATE).edit().putInt("perf", result ^ inverted).apply();
                    updateEdition();
                }));
    }

    private void setReadingReport(boolean reading) {
        readingReport = reading;
        boolean enabled = !reading && !task.status().busy;
        lastPerformance.setEnabled(enabled);
        saveShadow.setEnabled(enabled);
        copyLog.setEnabled(enabled);
    }

    private void readLog(boolean raw) {
        if (readingReport || launching || picking || task.status().busy) return;
        setReadingReport(true);
        Button action = raw ? copyLog : lastPerformance;
        action.setText("Reading…");
        // A resume can change the presenter long after the startup header.
        // Read off the UI thread even when copying just the tail.
        new Thread(() -> {
            String result;
            try {
                File log = new File(getFilesDir(), "logs/latest.log");
                if (raw && log.length() == 0) log = new File(getFilesDir(), "diagnostics/latest.log");
                result = raw ? PerformanceReport.logExcerpt(log) : PerformanceReport.read(log);
            } catch (IOException | SecurityException e) {
                result = null;
            }
            TraceArchive capture = null;
            if (!raw) {
                try { capture = TraceArchive.inspect(getFilesDir()); }
                catch (IOException | SecurityException ignored) { /* Timings are optional. */ }
            }
            final TraceArchive trace = capture;
            final String report = result;
            runOnUiThread(() -> {
                if (isDestroyed() || isFinishing()) return;
                setReadingReport(false);
                action.setText(raw ? "Copy last log" : "Last performance");
                if (!active || launching || picking || page != Page.ADVANCED) return;
                if (raw) {
                    if (report == null || report.isEmpty()) {
                        toast("No log yet. Run diagnostics or launch the game first.");
                        return;
                    }
                    String header = "TLS " + VERSION + " / " + Build.MODEL + " / API " + Build.VERSION.SDK_INT + "\n";
                    copyText("TLS Native log", header + report, "Log copied");
                    return;
                }
                final String device = Build.MODEL + "  /  Android API " + Build.VERSION.SDK_INT;
                // The standard message area scrolls independently of the action row.
                String summary = report == null || report.isEmpty() ? "No game log available." : report;
                String info = trace == null
                        ? "No trace available. Use Play in Smooth 60 with even pacing, the dedicated thread and frame timings on."
                        : "Trace · " + trace.pictures + " recent pictures"
                                + (trace.motion ? " · Motion data included" : "")
                                + (trace.thumbnails ? " · Game thumbnails available" : trace.motion || trace.weaponFrames > 0 ? "" : " · Timings only")
                                + (trace.weaponFrames > 0 ? "\nWeapon motion · " + trace.weaponFrames + " updates. Use Export trace → "
                                        + (trace.thumbnails ? "With thumbnails to identify the sword and hilt." : "Save ZIP for pose data.")
                                        : trace.weaponRequested ? "\nWeapon motion unavailable. Check free storage."
                                        : trace.motion ? "\nUse Export trace → " + (trace.thumbnails ? "Without images" : "Save ZIP")
                                        + " to share timings and motion data. No video needed." : "")
                                + "\nExport before playing again.";
                AlertDialog.Builder dialog = new AlertDialog.Builder(this).setTitle("Last performance")
                        .setMessage(info + "\n\n" + summary + "\n\n" + device)
                        .setNegativeButton("Close", null);
                if (trace != null) dialog.setNeutralButton("Export trace", (d, which) -> exportTrace(trace));
                if (report != null && !report.isEmpty()) dialog.setPositiveButton("Copy report", (d, which) ->
                        copyText("TLS performance", device + "\n" + report, "Report copied"));
                showAlert(dialog);
            });
        }, "TLS performance report").start();
    }

    private void copyText(String label, String text, String confirmation) {
        try {
            ClipboardManager clipboard = (ClipboardManager)getSystemService(CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText(label, text));
            if (Build.VERSION.SDK_INT < 33) toast(confirmation);
        } catch (SecurityException error) {
            toast("Could not copy to the clipboard.");
        }
    }

    private void toast(String text) {
        Toast.makeText(this, text, Toast.LENGTH_SHORT).show();
    }

    @Override public void onBackPressed() { handleBack(); }

    private void handleBack() {
        if (task.status().importing) selectSource(true);
        else if (page == Page.ADVANCED) navigate(Page.SETTINGS, advanced);
        else if (page == Page.SETTINGS) navigate(Page.HOME, settings);
        else finish();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        int code = event.getKeyCode();
        if (code == KeyEvent.KEYCODE_BUTTON_A || code == KeyEvent.KEYCODE_BUTTON_START) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                if (!(getCurrentFocus() instanceof Button)) defaultAction().requestFocusFromTouch();
            }
            // A matched down/up pair is required. A release from a previous screen cannot open Play.
            super.dispatchKeyEvent(confirmKey(event));
            return true;
        }
        if (code == KeyEvent.KEYCODE_BUTTON_B) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) handleBack();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private TextView text(LinearLayout parent, String title, int size, int color) {
        TextView view = new TextView(this);
        view.setText(title);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setLineSpacing(dp(2), 1);
        parent.addView(view);
        return view;
    }

    private GradientDrawable surface(int fill, int edge) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setCornerRadius(dp(5));
        drawable.setColor(fill);
        drawable.setStroke(dp(2), edge);
        return drawable;
    }

    private Button button(LinearLayout parent, String title, boolean primary, Runnable click) {
        Button view = new Button(this);
        view.setText(title);
        view.setAllCaps(false);
        view.setTextSize(16);
        view.setStateListAnimator(null);
        view.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        view.setPadding(dp(12), dp(9), dp(12), dp(9));
        view.setMinHeight(dp(48));
        view.setFocusable(true);
        view.setOnClickListener(v -> click.run());
        style(view, primary);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH, WRAP);
        lp.setMargins(0, dp(3), 0, dp(3));
        parent.addView(view, lp);
        return view;
    }

    private void style(Button view, boolean primary) {
        int normal = primary ? MINT : 0xff1a3241;
        int[][] states = {{-android.R.attr.state_enabled}, {android.R.attr.state_pressed},
                {android.R.attr.state_focused}, {}};
        StateListDrawable background = new StateListDrawable();
        background.addState(states[0], surface(0xff122533, 0xff122533));
        background.addState(states[1], surface(GOLD, GOLD));
        background.addState(states[2], surface(0xff155554, GOLD));
        background.addState(states[3], surface(normal, normal));
        view.setBackground(background);
        view.setTextColor(new ColorStateList(states, new int[] {
                0xff65828f, INK, PAPER, primary ? INK : PAPER}));
    }

    private LinearLayout panel(LinearLayout parent) {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        parent.addView(panel, MATCH, WRAP);
        return panel;
    }

    // Keep Back in the safe area even when a handheld needs to scroll
    // the actions. Both the on-screen button and controller B go up one level.
    private void buildNavigation(LinearLayout root, int margin) {
        navigation = new LinearLayout(this);
        navigation.setGravity(Gravity.CENTER_VERTICAL);
        navigation.setBackgroundColor(0x60041826);
        navigation.setPadding(margin, dp(2), margin, dp(2));
        root.addView(navigation, MATCH, WRAP);
        back = button(navigation, "‹  Back", false, this::handleBack);
        back.setId(View.generateViewId());
        back.setMinWidth(dp(102));
        back.getLayoutParams().width = WRAP;
        pageTitle = text(navigation, "", 23, PAPER);
        pageTitle.setTypeface(Typeface.SERIF);
        pageTitle.setAccessibilityHeading(true);
        pageTitle.setPaddingRelative(dp(20), 0, 0, 0);
    }

    private void buildScreen() {
        boolean compact = getResources().getConfiguration().screenWidthDp <
                620 * getResources().getConfiguration().fontScale;
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[] {0xff173d51, 0xff0b2234, 0xff071322}));
        root.setOnApplyWindowInsetsListener((v, bars) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets in = bars.getInsets(android.view.WindowInsets.Type.displayCutout()
                        | android.view.WindowInsets.Type.systemBars() | android.view.WindowInsets.Type.mandatorySystemGestures());
                v.setPadding(in.left, in.top, in.right, in.bottom);
            } else {
                v.setPadding(bars.getSystemWindowInsetLeft(), bars.getSystemWindowInsetTop(),
                        bars.getSystemWindowInsetRight(), bars.getSystemWindowInsetBottom());
            }
            return bars;
        });
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        int margin = dp(compact ? 14 : 26);
        buildNavigation(root, margin);
        scroll = new ScrollView(this);
        scroll.setFocusable(false);
        scroll.setFillViewport(true);
        root.addView(scroll, new LinearLayout.LayoutParams(MATCH, 0, 1));
        scroll.addView(row);
        LinearLayout info = new LinearLayout(this), actions = new LinearLayout(this);
        info.setOrientation(LinearLayout.VERTICAL);
        info.setGravity(Gravity.CENTER);
        info.setPadding(margin, dp(12), margin, dp(12));
        actions.setOrientation(LinearLayout.VERTICAL);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        actions.setPadding(margin, dp(12), margin, dp(12));
        actions.setBackgroundColor(0x50041826);
        // Match all three heights so LinearLayout measures the row from its tallest
        // column. A wrapping info panel alone can shrink the last buttons to zero.
        row.addView(info, new LinearLayout.LayoutParams(0, MATCH, compact ? 1.04f : 1.2f));
        View divider = new View(this);
        divider.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0x00e6c682, GOLD, 0x00e6c682}));
        row.addView(divider, dp(1), MATCH);
        row.addView(actions, new LinearLayout.LayoutParams(0, MATCH, 1));
        int emblem = getResources().getIdentifier("tls_emblem", "drawable", getPackageName());
        if (emblem == 0) emblem = getResources().getIdentifier("tls_emblem", "drawable", "org.laststory.nativeport.portable");
        if (emblem != 0) {
            ImageView crest = new ImageView(this);
            BitmapFactory.Options decode = new BitmapFactory.Options();
            decode.inSampleSize = 2;
            crest.setImageBitmap(BitmapFactory.decodeResource(getResources(), emblem, decode));
            int size = dp(Math.min(154, Math.max(48, getResources().getConfiguration().screenHeightDp / 4)));
            info.addView(crest, size, size);
        }
        edition = text(info, "", 11, GOLD);
        edition.setLetterSpacing(compact ? 0.05f : 0.12f);
        TextView name = text(info, "The Last Story Native", compact ? 24 : 30, PAPER);
        name.setTypeface(Typeface.SERIF);
        name.setAccessibilityHeading(true);
        name.setPadding(0, dp(3), 0, dp(8));
        View rule = new View(this);
        rule.setBackground(new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT,
                new int[] {0x00e6c682, GOLD, 0x00e6c682}));
        info.addView(rule, MATCH, dp(1));
        stage = text(info, "", 12, MINT);
        stage.setLetterSpacing(0.10f);
        stage.setPadding(0, dp(12), 0, 0);
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setProgressTintList(ColorStateList.valueOf(MINT));
        progress.setIndeterminateTintList(ColorStateList.valueOf(MINT));
        info.addView(progress, new LinearLayout.LayoutParams(MATCH, dp(16)));
        description = text(info, "", 15, PAPER);
        description.setPadding(0, dp(6), 0, dp(9));
        note = text(info, "", 13, SOFT);
        for (TextView label : new TextView[]{edition, name, stage, description, note}) label.setGravity(Gravity.CENTER);
        home = panel(actions);
        options = panel(actions);
        tools = panel(actions);
        play = button(home, "Play", true, () -> launch(false));
        play.setTextSize(18);
        retry = button(home, "Retry compilation", true, () -> {
            task.retryCompilation();
            refresh();
        });
        rvz = button(home, "Choose RVZ", true, () -> selectSource(true));
        folder = button(home, "Choose folder", false, () -> selectSource(false));
        settings = button(home, "Settings", false, () -> navigate(Page.SETTINGS, graphics));
        saves = button(home, "Manage saves", false, this::manageSaves);
        button(home, "Help & about", false, this::help);
        graphics = button(options, "Graphics", false, this::graphicsSettings);
        if (BuildVariant.DEVICE) audio = button(options, "Audio", false, this::audioSettings);
        language = button(options, "Game language", false, this::languageSettings);
        voices = button(options, VOICE_OPTION, false, this::voiceSettings);
        textures = button(options, HD_OPTION, false, this::textureSettings);
        controls = button(options, "Controls", false, () -> {
            if (!task.status().busy) startActivity(new Intent(this, ControlsActivity.class));
        });
        files = button(options, "Game files", false, this::gameFiles);
        advanced = button(options, "Advanced", false, () -> navigate(Page.ADVANCED, performance));
        performance = button(tools, "Performance", false, this::performanceSettings);
        lastPerformance = button(tools, "Last performance", false, () -> readLog(false));
        saveShadow = button(tools, "Shadow replay", false, this::saveShadowReplay);
        benchmark = button(tools, "Benchmark", false, () -> {
            if (launching || picking || task.status().busy || !task.status().ready) return;
            if (!task.ensureCache()) { refresh(); return; }
            try {
                installKeys();
                launching = true;
                startActivity(new Intent(this, BenchmarkActivity.class));
            } catch (IOException | ActivityNotFoundException | SecurityException error) {
                launching = false;
                toast("Could not open the benchmark. Check available storage.");
            }
        });
        button(tools, "Run diagnostics", false, () -> launch(true));
        copyLog = button(tools, "Copy last log", false, () -> readLog(true));
        for (Button first : new Button[]{graphics, performance}) {
            first.setId(View.generateViewId());
            first.setNextFocusUpId(back.getId());
        }
        setContentView(root);
    }
}

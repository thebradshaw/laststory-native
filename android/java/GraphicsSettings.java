package org.laststory.nativeport;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.TextView;

/** A full-window dialog leaves its actions reachable on short landscape screens. */
final class GraphicsSettings {
    private static final int INK = 0xff0c1822, PAPER = 0xfffff4d9, SOFT = 0xffb5cdd6;
    private static final int MINT = 0xff97ebe0, GOLD = 0xffe6c682, TILE = 0xff1b3544;
    private static final int MATCH = ViewGroup.LayoutParams.MATCH_PARENT;
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;
    private final Activity activity;
    private final Dialog dialog;
    private final Runnable onSave;
    private final String trialUnavailable;
    private final Native60Trial trial;
    private final GraphicsOptions options;
    private final CheckBox[] switches = new CheckBox[4];
    private RadioGroup resolution, frames, bloom;
    private TextView cost, advice;
    private ScrollView scroll;
    private Button save, preset;
    private CheckBox fps;

    static GraphicsOptions read(Context context) {
        return new GraphicsOptions(context.getSharedPreferences("runtime", Context.MODE_PRIVATE)
                .getInt(GraphicsOptions.KEY, BuildVariant.STATIC ? GraphicsOptions.PRESET_1080P60 : 0));
    }

    interface Native60Trial { boolean launch(GraphicsOptions draft); }

    GraphicsSettings(Activity activity, Runnable onSave, String trialUnavailable, Native60Trial trial) {
        this.activity = activity;
        this.onSave = onSave;
        this.trialUnavailable = trialUnavailable;
        this.trial = trial;
        options = read(activity);
        dialog = new Dialog(activity, android.R.style.Theme_Material_NoActionBar_Fullscreen);
    }

    void show() {
        Configuration c = activity.getResources().getConfiguration();
        boolean wide = c.screenWidthDp >= 610 * c.fontScale;
        LinearLayout root = new LinearLayout(activity);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(INK);
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            v.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                    insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
            return insets;
        });
        LinearLayout bar = row(root);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(18), dp(6), dp(14), dp(6));
        TextView title = text(bar, "Graphics", 23, PAPER);
        title.setTypeface(Typeface.SERIF);
        title.setLayoutParams(new LinearLayout.LayoutParams(0, WRAP, 1));
        action(bar, "Reset", false, this::reset);
        action(bar, "Cancel", false, dialog::dismiss);
        save = action(bar, "Save", true, () -> {
            android.content.SharedPreferences runtime = activity.getSharedPreferences("runtime", Context.MODE_PRIVATE);
            int perf = runtime.getInt("perf", 3);
            runtime.edit().putInt(GraphicsOptions.KEY, options.encode())
                    .putInt("perf", fps.isChecked() ? perf | 4 : perf & ~4).apply();
            onSave.run();
            dialog.dismiss();
        });

        scroll = new ScrollView(activity);
        root.addView(scroll, new LinearLayout.LayoutParams(MATCH, 0, 1));
        LinearLayout body = new LinearLayout(activity);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(18), 0, dp(18), dp(14));
        scroll.addView(body);
        LinearLayout quick = row(body);
        quick.setGravity(Gravity.CENTER_VERTICAL);
        quick.setBaselineAligned(false);
        quick.setPadding(dp(2), dp(6), dp(2), dp(2));
        if (!wide) quick.setOrientation(LinearLayout.VERTICAL);
        preset = action(quick, "1080p+ / 60", true, this::applyPreset);
        preset.setLayoutParams(new LinearLayout.LayoutParams(wide ? WRAP : MATCH, WRAP));
        TextView hint = text(quick, "3×  ·  " + GraphicsOptions.dimensions(GraphicsOptions.SCALE_3X)
                + " fitted to 16:9. Smooth 60 keeps 30 game updates per second.\nChanges apply the next time you press Play.", 13, SOFT);
        if (wide) {
            hint.setLayoutParams(new LinearLayout.LayoutParams(0, WRAP, 1));
            hint.setPadding(dp(14), 0, dp(6), 0);
        }
        heading(body, "Internal resolution");
        String[] sizes = GraphicsOptions.SCALE.clone();
        if (wide) for (int i = 0; i < sizes.length; i++)
            sizes[i] += "\n" + GraphicsOptions.dimensions(i);
        resolution = choices(body, sizes, options.scale, i -> { options.scale = i; update(); });
        cost = text(body, "", 13, SOFT);

        LinearLayout columns = row(body);
        if (!wide) columns.setOrientation(LinearLayout.VERTICAL);
        LinearLayout left = column(columns, wide);
        LinearLayout right = column(columns, wide);
        if (wide) left.setPadding(0, 0, dp(18), 0);
        heading(left, "Frame rate");
        frames = choices(left, new String[] {"Original 30", "Smooth 60"}, options.smooth ? 1 : 0,
                i -> { options.smooth = i == 1; update(); });
        advice = text(left, "", 13, SOFT);
        fps = checkBox(left, "Show FPS and render time");
        fps.setChecked((activity.getSharedPreferences("runtime", Context.MODE_PRIVATE).getInt("perf", 3) & 4) != 0);
        heading(left, "Bloom");
        bloom = choices(left, GraphicsOptions.BLOOM, options.bloom, i -> options.bloom = i);

        heading(right, "Effects");
        effect(right, 0, "High-quality shadows", GraphicsOptions.SHADOWS);
        effect(right, 1, "Disable colour grading", GraphicsOptions.NO_GRADING);
        effect(right, 2, "Soften depth of field", GraphicsOptions.SOFT_FOCUS);
        effect(right, 3, "Half-strength light shafts", GraphicsOptions.HALF_RAYS);

        heading(body, "Experimental");
        Button test = action(body, "Test Native 60", false, this::confirmNative60);
        test.setLayoutParams(new LinearLayout.LayoutParams(MATCH, WRAP));
        if (trialUnavailable != null) {
            test.setEnabled(false);
            test.setAlpha(0.55f);
            text(body, trialUnavailable, 13, GOLD);
        }
        update();

        dialog.setContentView(root);
        dialog.setTitle("Graphics");
        dialog.setOnKeyListener((d, key, event) -> {
            boolean back = key == KeyEvent.KEYCODE_BUTTON_B;
            boolean start = key == KeyEvent.KEYCODE_BUTTON_START;
            if (!back && !start && key != KeyEvent.KEYCODE_BUTTON_A) return false;
            if (!back && !start) {
                if (dialog.getCurrentFocus() == null) preset.requestFocusFromTouch();
                dialog.dispatchKeyEvent(ImportActivity.confirmKey(event));
            } else if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) {
                if (back) dialog.dismiss();
                else save.performClick();
            }
            return true;
        });
        dialog.show();
        preset.requestFocus();
    }

    private void confirmNative60() {
        if (trialUnavailable != null) return;
        ImportActivity.showAlert(new AlertDialog.Builder(activity)
                .setTitle("Test Native 60 for one launch?")
                .setMessage(GraphicsOptions.SCALE[options.scale] + "  ·  " + GraphicsOptions.dimensions(options.scale)
                        + "  ·  Selected effects\n\n"
                        + "Targets 60 game updates per second without interpolation. Movement, combat and cutscenes may run at the wrong speed.\n\n"
                        + "Each test uses a fresh temporary copy of your saves. The next test discards test progress. "
                        + "Your normal saves and settings stay unchanged.")
                .setNegativeButton("Cancel", null)
                .setPositiveButton("Start test", (d, which) -> {
                    if (trial.launch(options)) dialog.dismiss();
                }));
    }

    private void applyPreset() {
        options.apply1080p60();
        select(resolution, options.scale);
        select(frames, options.smooth ? 1 : 0);
    }

    private void reset() {
        select(resolution, 0);
        select(frames, 0);
        select(bloom, 0);
        fps.setChecked(false);
        for (CheckBox effect : switches) effect.setChecked(false);
        scroll.smoothScrollTo(0, 0);
    }

    private void update() {
        if (cost == null || advice == null) return;
        preset.setText(options.is1080p60() ? "1080p+ / 60  ✓" : "1080p+ / 60");
        String pixels = options.scale == 0 ? "Original pixel count" : options.pixelCost() + " original pixel count";
        cost.setText(GraphicsOptions.dimensions(options.scale) + " before 16:9 scaling  ·  " + pixels);
        boolean heavy = options.smooth && options.scale >= 2;
        advice.setTextColor(heavy ? GOLD : SOFT);
        advice.setText(options.smooth
                ? "Experimental interpolation. Game logic stays at 30 FPS."
                  + (heavy ? " At 2× or higher, reduce resolution if frames drop or the device gets hot." : "")
                : "Original timing. Smooth 60 adds experimental in-between frames.");
    }

    private CheckBox checkBox(LinearLayout parent, String name) {
        CheckBox button = new CheckBox(activity);
        button.setText(name);
        button.setTextColor(PAPER);
        button.setButtonTintList(ColorStateList.valueOf(MINT));
        button.setTextSize(15);
        button.setMinHeight(dp(48));
        button.setPadding(dp(8), 0, 0, 0);
        parent.addView(button, MATCH, WRAP);
        return button;
    }

    private void effect(LinearLayout parent, int i, String name, int mask) {
        CheckBox button = checkBox(parent, name);
        switches[i] = button;
        button.setChecked((options.effects & mask) != 0);
        button.setOnCheckedChangeListener((v, checked) -> {
            if (checked) options.effects |= mask; else options.effects &= ~mask;
        });
    }

    private interface Select { void changed(int index); }

    private RadioGroup choices(LinearLayout parent, String[] names, int selected, Select listener) {
        RadioGroup group = new RadioGroup(activity);
        group.setOrientation(LinearLayout.HORIZONTAL);
        parent.addView(group, MATCH, WRAP);
        for (String name : names) {
            RadioButton item = new RadioButton(activity);
            item.setId(View.generateViewId());
            item.setButtonDrawable(null);
            item.setText(name);
            item.setGravity(Gravity.CENTER);
            tile(item, false);
            RadioGroup.LayoutParams p = new RadioGroup.LayoutParams(0, MATCH, 1);
            p.setMargins(dp(2), dp(2), dp(2), dp(2));
            group.addView(item, p);
        }
        select(group, selected);
        group.setOnCheckedChangeListener((g, id) -> {
            if (id != View.NO_ID) listener.changed(g.indexOfChild(g.findViewById(id)));
        });
        return group;
    }

    private void select(RadioGroup group, int i) { group.check(group.getChildAt(i).getId()); }

    private Button action(LinearLayout bar, String label, boolean primary, Runnable run) {
        Button button = new Button(activity);
        button.setText(label);
        button.setOnClickListener(v -> run.run());
        tile(button, primary);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(WRAP, WRAP);
        p.leftMargin = dp(6);
        bar.addView(button, p);
        return button;
    }

    private GradientDrawable background(int colour, boolean focused) {
        GradientDrawable b = new GradientDrawable();
        b.setColor(colour);
        b.setCornerRadius(dp(8));
        if (focused) b.setStroke(dp(2), GOLD);
        return b;
    }

    private void tile(Button b, boolean primary) {
        b.setAllCaps(false);
        b.setSingleLine(false);
        b.setTextSize(14);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setMinWidth(dp(48));
        b.setMinHeight(dp(48));
        int horizontal = dp(b instanceof RadioButton ? 2 : 14);
        b.setPadding(horizontal, dp(4), horizontal, dp(4));
        int[][] states = {{android.R.attr.state_pressed}, {android.R.attr.state_checked, android.R.attr.state_focused},
                {android.R.attr.state_checked}, {android.R.attr.state_focused}, {}};
        StateListDrawable bg = new StateListDrawable();
        bg.addState(states[0], background(GOLD, true));
        bg.addState(states[1], background(MINT, true));
        bg.addState(states[2], background(MINT, false));
        bg.addState(states[3], background(primary ? MINT : TILE, true));
        bg.addState(states[4], background(primary ? MINT : TILE, false));
        b.setBackground(bg);
        b.setTextColor(new ColorStateList(states, new int[] {INK, INK, INK,
                primary ? INK : PAPER, primary ? INK : PAPER}));
    }

    private int dp(int value) {
        return Math.round(value * activity.getResources().getDisplayMetrics().density);
    }

    private LinearLayout row(LinearLayout parent) {
        LinearLayout row = new LinearLayout(activity);
        parent.addView(row, MATCH, WRAP);
        return row;
    }

    private LinearLayout column(LinearLayout parent, boolean wide) {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        parent.addView(column, wide ? new LinearLayout.LayoutParams(0, WRAP, 1)
                : new LinearLayout.LayoutParams(MATCH, WRAP));
        return column;
    }

    private TextView text(LinearLayout parent, String s, int size, int colour) {
        TextView t = new TextView(activity);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(colour);
        t.setPadding(dp(2), dp(3), dp(2), dp(3));
        parent.addView(t, MATCH, WRAP);
        return t;
    }

    private void heading(LinearLayout parent, String s) {
        TextView label = text(parent, s, 14, MINT);
        label.setTypeface(Typeface.DEFAULT_BOLD);
        label.setPadding(dp(2), dp(8), dp(2), dp(2));
    }
}

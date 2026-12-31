package org.laststory.nativeport;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

/** Offline preview. Touches here never reach the game. */
public final class ControlsActivity extends Activity {
    static final String[] MODES = { "Auto", "On", "Off" };
    private static final int INK = 0xff0c1822, PAPER = 0xfffff4d9, SOFT = 0xffb5cdd6, MINT = 0xff97ebe0;
    private final Button[] modeButtons = new Button[3];
    private Switch swapAB, swapXY;
    private TextView hint, sample;
    private TouchOverlay overlay;
    private SharedPreferences prefs;
    private int mode, size, opacity;
    private boolean feedback;

    private int dp(float value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private TextView label(LinearLayout parent, String title, int sp, int color) {
        TextView t = new TextView(this);
        t.setText(title); t.setTextSize(sp); t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        parent.addView(t, new LinearLayout.LayoutParams(-1, -2));
        return t;
    }

    private GradientDrawable tile(int color, boolean focused) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color); d.setCornerRadius(dp(9));
        if (focused) d.setStroke(dp(2), 0xffe6c682);
        return d;
    }
    private void style(Button button, boolean selected) {
        int fill = selected ? MINT : 0xff1b3544;
        StateListDrawable bg = new StateListDrawable();
        bg.addState(new int[] {android.R.attr.state_pressed}, tile(selected ? 0xffffca90 : 0xff37586a, false));
        bg.addState(new int[] {android.R.attr.state_focused}, tile(fill, true));
        bg.addState(new int[0], tile(fill, false));
        button.setBackground(bg);
        button.setTextColor(selected ? INK : PAPER);
    }

    private Button action(LinearLayout row, String name, Runnable run) {
        Button b = new Button(this);
        b.setFocusable(true);
        b.setText(name); b.setAllCaps(false); b.setTextSize(14); b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setPadding(0, 0, 0, 0); b.setMinWidth(0);
        b.setOnClickListener(v -> run.run());
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, dp(48), 1);
        p.setMargins(dp(2), dp(2), dp(2), dp(2));
        row.addView(b, p);
        return b;
    }

    private void mode(int value) {
        mode = value;
        for (int i = 0; i < modeButtons.length; i++) {
            style(modeButtons[i], mode == i);
            modeButtons[i].setSelected(mode == i);
        }
        hint.setText(mode == TouchOverlay.AUTO ? "Hides when you use a gamepad"
                : mode == TouchOverlay.ON ? "Stays on with a gamepad" : "Preview only • Hidden in game");
    }

    private void slider(LinearLayout body, String name, int low, int high, int initial, boolean resize) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        body.addView(row, -1, dp(48));
        TextView title = label(row, name, 13, PAPER);
        title.setGravity(Gravity.START);
        title.setLayoutParams(new LinearLayout.LayoutParams(dp(51), -2));
        SeekBar seek = new SeekBar(this);
        seek.setContentDescription(name);
        seek.setMax(high - low); seek.setProgress(initial - low);
        seek.setThumbTintList(ColorStateList.valueOf(MINT));
        seek.setProgressTintList(ColorStateList.valueOf(MINT));
        row.addView(seek, new LinearLayout.LayoutParams(0, -1, 1));
        TextView number = label(row, initial + "%", 13, MINT);
        number.setGravity(Gravity.END);
        number.setLayoutParams(new LinearLayout.LayoutParams(dp(45), -2));
        seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar v, int p, boolean user) {
                int value = low + p;
                number.setText(value + "%");
                if (resize) overlay.size(size = value);
                else overlay.opacity(opacity = value);
            }
            @Override public void onStartTrackingTouch(SeekBar v) {}
            @Override public void onStopTrackingTouch(SeekBar v) {}
        });
    }

    private String lastReadout = "";
    private void preview(TouchPad p, boolean clear) {
        if (sample == null) return;
        StringBuilder keys = new StringBuilder();
        if (p.left.owner >= 0) keys.append("Move  ");
        if (p.right.owner >= 0) keys.append("Look  ");
        if ((p.buttons & TouchPad.UP) != 0) keys.append("↑ ");
        if ((p.buttons & TouchPad.LEFT) != 0) keys.append("← ");
        if ((p.buttons & TouchPad.DOWN) != 0) keys.append("↓ ");
        if ((p.buttons & TouchPad.RIGHT) != 0) keys.append("→ ");
        for (TouchPad.Key key : p.keys) if ((p.buttons & key.bit) != 0) keys.append(key.label).append("  ");
        String readout = keys.length() == 0 ? "Try the sticks and buttons" : keys.toString().trim();
        if (!readout.equals(lastReadout)) sample.setText(lastReadout = readout);
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        prefs = getSharedPreferences(TouchOverlay.PREFS, MODE_PRIVATE);
        Intent values = TouchOverlay.configure(this, new Intent());
        size = values.getIntExtra(TouchOverlay.SIZE, 100);
        opacity = values.getIntExtra(TouchOverlay.OPACITY, 60);
        feedback = values.getBooleanExtra(TouchOverlay.HAPTICS, true);
        FrameLayout root = new FrameLayout(this);
        root.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[] {0xff133441, INK, 0xff102532}));
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            v.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                    insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
            return insets;
        });
        overlay = new TouchOverlay(this, values, true, this::preview);
        root.addView(overlay, new FrameLayout.LayoutParams(-1, -1));
        ScrollView scroll = new ScrollView(this);
        scroll.setVerticalScrollBarEnabled(false);
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setGravity(Gravity.CENTER);
        body.setPadding(dp(4), dp(6), dp(4), dp(6));
        scroll.addView(body);
        swapAB = controllerSwitch(body, values.getBooleanExtra(TouchOverlay.SWAP_AB, false),
                "Swap A/B on controller", "A on the bottom  ·  B right", "A on the right  ·  B below");
        swapXY = controllerSwitch(body, values.getBooleanExtra(TouchOverlay.SWAP_XY, false),
                "Swap X/Y on controller", "X on top  ·  Y on the left", "X on the left  ·  Y on top");
        TextView title = label(body, "Touch controls", 23, PAPER);
        title.setTypeface(Typeface.SERIF);
        sample = label(body, "Try the sticks and buttons", 13, MINT);
        sample.setSingleLine(true);
        sample.setPadding(0, dp(3), 0, dp(6));
        LinearLayout modes = new LinearLayout(this);
        body.addView(modes, -1, -2);
        for (int i = 0; i < MODES.length; i++) {
            final int id = i;
            modeButtons[i] = action(modes, MODES[i], () -> mode(id));
        }
        hint = label(body, "", 12, SOFT);
        hint.setPadding(0, dp(4), 0, dp(6));
        mode(Math.max(0, Math.min(MODES.length - 1, values.getIntExtra(TouchOverlay.MODE, TouchOverlay.AUTO))));
        slider(body, "Size", 85, 115, size, true);
        slider(body, "Opacity", 25, 100, opacity, false);
        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.CENTER_VERTICAL);
        actions.setPadding(0, dp(6), 0, 0);
        body.addView(actions, -1, -2);
        Switch buzz = new Switch(this);
        buzz.setText("Haptics"); buzz.setTextSize(13); buzz.setTextColor(PAPER);
        buzz.setSwitchPadding(dp(4));
        buzz.setChecked(feedback);
        buzz.setOnCheckedChangeListener((v, value) -> overlay.feedback(feedback = value));
        actions.addView(buzz, new LinearLayout.LayoutParams(-2, dp(47)));
        buzz.setPadding(0, 0, dp(12), 0);
        Button done = action(actions, "Done", this::finish);
        style(done, true);
        FrameLayout.LayoutParams box = new FrameLayout.LayoutParams(dp(260), -2, Gravity.CENTER);
        root.addView(scroll, box);
        overlay.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob) -> {
            float u = Math.min(Math.min((b-t) / 360f, (r-l) / 598f), getResources().getDisplayMetrics().density * 1.26f);
            int width = Math.min(dp(278), Math.max(dp(172), (int)((r-l) - 440*u)));
            if (width != box.width) { box.width = width; scroll.setLayoutParams(box); }
        });
        setContentView(root);
        swapAB.requestFocus();
    }

    private Switch controllerSwitch(LinearLayout body, boolean initial, String title, String normal, String swapped) {
        Switch toggle = new Switch(this);
        toggle.setTextSize(14);
        toggle.setTextColor(PAPER);
        toggle.setSwitchPadding(dp(8));
        toggle.setMinHeight(dp(48));
        toggle.setChecked(initial);
        toggle.setText(title + "\n" + (initial ? swapped : normal));
        toggle.setOnCheckedChangeListener((v, checked) -> v.setText(title + "\n" + (checked ? swapped : normal)));
        body.addView(toggle, -1, -2);
        return toggle;
    }

    @Override protected void onPause() {
        overlay.reset();
        prefs.edit().putInt(TouchOverlay.MODE, mode).putInt(TouchOverlay.SIZE, size)
                .putInt(TouchOverlay.OPACITY, opacity).putBoolean(TouchOverlay.HAPTICS, feedback)
                .putBoolean(TouchOverlay.SWAP_AB, swapAB.isChecked())
                .putBoolean(TouchOverlay.SWAP_XY, swapXY.isChecked()).apply();
        super.onPause();
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_A) {
            if (getCurrentFocus() == null) swapAB.requestFocusFromTouch();
            super.dispatchKeyEvent(ImportActivity.confirmKey(e));
            return true;
        }
        if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B || e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_START) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) finish();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }
}

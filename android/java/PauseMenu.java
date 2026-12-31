package org.laststory.nativeport;

import android.app.Activity;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.hardware.input.InputManager;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import java.util.EnumMap;

import org.laststory.nativeport.PauseNavigation.Action;
import org.laststory.nativeport.PauseNavigation.Page;

/** Modal sibling of the existing SDL surface. No Activity transition or framebuffer copy. */
final class PauseMenu extends FrameLayout implements InputManager.InputDeviceListener {
    private static final int PAPER = 0xfffff4dd, GOLD = 0xffe6c682, MINT = 0xffa2ebe0, SOFT = 0xffc3d5da;
    private static final String[] MODES = {"Auto", "On", "Off"};
    private final Intent settings;
    private final Runnable resume, exit, changed;
    private final PauseNavigation nav = new PauseNavigation();
    private final EnumMap<Action, View> rows = new EnumMap<>(Action.class);
    private final ScrollView pane;
    private final LinearLayout body;
    private final FrameLayout left;
    private final InputManager devices;
    private final GradientDrawable edge = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
            new int[]{0x00e6c682, 0xadbe996b, 0xfffce2a1, 0xadbe996b, 0x00e6c682});
    private final Paint jewel = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final boolean compact;
    private int mode, size, opacity;
    private boolean feedback, swapAB, swapXY, finished;
    private TouchOverlay preview;
    private TextView modeHint;
    private SeekBar sizeBar, opacityBar;
    private final Button[] modes = new Button[MODES.length];
    private Button buzz, ab, xy;

    PauseMenu(Activity host, Intent settings, Runnable resume, Runnable exit, Runnable changed) {
        super(host);
        this.settings = settings;
        this.resume = resume;
        this.exit = exit;
        this.changed = changed;
        compact = getResources().getConfiguration().screenHeightDp < 370;
        mode = Math.max(0, Math.min(2, settings.getIntExtra(TouchOverlay.MODE, TouchOverlay.AUTO)));
        size = Math.max(85, Math.min(115, settings.getIntExtra(TouchOverlay.SIZE, 100)));
        opacity = Math.max(25, Math.min(100, settings.getIntExtra(TouchOverlay.OPACITY, 60)));
        feedback = settings.getBooleanExtra(TouchOverlay.HAPTICS, true);
        swapAB = settings.getBooleanExtra(TouchOverlay.SWAP_AB, false);
        swapXY = settings.getBooleanExtra(TouchOverlay.SWAP_XY, false);
        devices = host.getSystemService(InputManager.class);

        setClickable(true);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        setMotionEventSplittingEnabled(false);
        setBackground(new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{0x40051321, 0x87051321, 0xed07131f}));
        left = new FrameLayout(host);
        addView(left, new LayoutParams(-2, -1, Gravity.LEFT));
        pane = new ScrollView(host);
        pane.setFillViewport(true);
        pane.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xf7143541, 0xfb0b2230, 0xfe071522}));
        pane.setFocusable(false);
        body = new LinearLayout(host);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setGravity(Gravity.CENTER_VERTICAL);
        body.setPadding(dp(20), dp(9), dp(20), dp(9));
        pane.addView(body, -1, -2);
        addView(pane, new LayoutParams(-2, -1, Gravity.RIGHT));
        setOnApplyWindowInsetsListener((v, bars) -> {
            int l, t, r, b;
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets in = bars.getInsets(WindowInsets.Type.displayCutout()
                        | WindowInsets.Type.systemBars() | WindowInsets.Type.mandatorySystemGestures());
                l = in.left; t = in.top; r = in.right; b = in.bottom;
            } else {
                l = bars.getSystemWindowInsetLeft(); t = bars.getSystemWindowInsetTop();
                r = bars.getSystemWindowInsetRight(); b = bars.getSystemWindowInsetBottom();
                android.view.DisplayCutout cut = bars.getDisplayCutout();
                if (cut != null) {
                    l = Math.max(l, cut.getSafeInsetLeft()); r = Math.max(r, cut.getSafeInsetRight());
                    t = Math.max(t, cut.getSafeInsetTop()); b = Math.max(b, cut.getSafeInsetBottom());
                }
            }
            left.setPadding(l, t, 0, b);
            pane.setPadding(0, t, r, b);
            return bars;
        });
    }

    private int dp(float n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (devices != null) devices.registerInputDeviceListener(this, null);
    }

    @Override protected void onDetachedFromWindow() {
        if (devices != null) devices.unregisterInputDeviceListener(this);
        nav.cancelInput();
        super.onDetachedFromWindow();
    }

    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus) nav.cancelInput();
    }

    @Override public void onInputDeviceAdded(int id) { nav.cancelInput(); }
    @Override public void onInputDeviceRemoved(int id) { nav.cancelInput(); }
    @Override public void onInputDeviceChanged(int id) { nav.cancelInput(); }

    @Override protected void dispatchDraw(Canvas c) {
        super.dispatchDraw(c);
        int x = pane.getLeft();
        edge.setBounds(x, 0, x + Math.max(1, dp(1)), getHeight());
        edge.draw(c);
        c.save();
        c.translate(x, getHeight() / 2f);
        c.rotate(45);
        diamond(c, 7, GOLD);
        diamond(c, 6, 0xff071a28);
        diamond(c, 4, GOLD);
        diamond(c, 3, MINT);
        c.restore();
    }

    private void diamond(Canvas c, int radius, int color) {
        jewel.setColor(color);
        int s = dp(radius);
        c.drawRect(-s, -s, s, s, jewel);
    }

    @Override protected void onMeasure(int w, int h) {
        int width = MeasureSpec.getSize(w);
        boolean edit = nav.page() == Page.CONTROLS;
        int side = Math.max(dp(edit ? 315 : 282), Math.round(width * (edit ? .5f : .43f)));
        side = Math.min(width, Math.min(dp(510), side) + pane.getPaddingRight());
        pane.getLayoutParams().width = side;
        left.getLayoutParams().width = width - side;
        super.onMeasure(w, h);
    }

    private TextView text(LinearLayout parent, String label, int sp, int colour) {
        TextView t = new TextView(getContext());
        t.setText(label);
        t.setTextSize(sp);
        t.setTextColor(colour);
        t.setGravity(Gravity.CENTER);
        t.setIncludeFontPadding(false);
        parent.addView(t, -1, -2);
        return t;
    }

    private GradientDrawable tile(int fill, int border) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(dp(4));
        d.setStroke(Math.max(1, dp(1)), border);
        return d;
    }

    private void register(Action a, View target) {
        boolean danger = a == Action.END;
        StateListDrawable bg = new StateListDrawable();
        bg.addState(new int[]{android.R.attr.state_pressed}, tile(danger ? 0xff8e3936 : 0xff257a75, PAPER));
        GradientDrawable selected = tile(0xff622929, GOLD);
        if (!danger) {
            selected.setOrientation(GradientDrawable.Orientation.LEFT_RIGHT);
            selected.setColors(new int[]{0xff1b625f, 0xff134e53, 0xff123540});
        }
        bg.addState(new int[]{android.R.attr.state_activated}, selected);
        bg.addState(new int[0], tile(0x30091c29, 0x20477982));
        target.setBackground(bg);
        rows.put(a, target);
    }

    private void highlight(Action a) {
        nav.select(a);
        for (Action key : rows.keySet()) rows.get(key).setActivated(key == nav.current());
    }

    private static Path line(float... xy) {
        Path p = new Path();
        p.moveTo(xy[0], xy[1]);
        for (int i = 2; i < xy.length; i += 2) p.lineTo(xy[i], xy[i + 1]);
        return p;
    }

    // Simplify the launcher emblem at small sizes. Avoid decoding the large
    // icon from storage when the player pauses.
    private void crest() {
        View symbol = new View(getContext()) {
            final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            final Path moon = line(45, 13);
            final Path blade = line(24, 0, 28, 9, 27, 35, 21, 35, 20, 9);
            final Path bevel = line(24, 0, 28, 9, 27, 35, 24, 35);
            final Path grip = line(22, 38, 26, 38, 26, 55, 28, 57, 24, 63, 20, 57, 22, 55);
            final Path guard = line(11, 45, 14, 41, 21, 39, 24, 34, 28, 39, 44, 39,
                    48, 36, 46, 42, 30, 44, 24, 48, 19, 43);
            final Path gem = line(21, 41, 24, 37, 27, 41, 24, 45);
            final Path ribbon = new Path(), star = line(33, 10, 34, 14, 38, 15, 34, 16,
                    33, 20, 32, 16, 28, 15, 32, 14);
            {
                moon.cubicTo(21, -9, -24, 32, 22, 51);
                moon.cubicTo(-9, 32, 22, -4, 45, 13);
                ribbon.moveTo(20, 51);
                ribbon.cubicTo(32, 43, 30, 59, 47, 46);
                ribbon.cubicTo(55, 41, 58, 45, 61, 35);
                ribbon.cubicTo(62, 54, 37, 61, 28, 53);
                ribbon.quadTo(24, 51, 20, 55);
            }
            @Override protected void onDraw(Canvas c) {
                float scale = Math.min(getHeight(), getWidth()) / 64f;
                c.save();
                c.translate(getWidth() * .5f - 32 * scale, 0);
                c.scale(scale, scale);
                p.setColor(GOLD); c.drawPath(moon, p); c.drawPath(grip, p);
                p.setColor(PAPER); c.drawPath(blade, p); c.drawPath(star, p);
                p.setColor(0xff94adbd); c.drawPath(bevel, p);
                p.setColor(GOLD); c.drawPath(guard, p);
                p.setColor(MINT); c.drawPath(gem, p); c.drawPath(ribbon, p);
                c.restore();
            }
        };
        body.addView(symbol, -1, dp(compact ? 41 : 56));
    }

    private void graphicsBadge() {
        int bits = settings.getIntExtra(GraphicsOptions.KEY, 0);
        GraphicsOptions preset = new GraphicsOptions(bits);
        TextView badge = new TextView(getContext());
        badge.setText(GraphicsOptions.SCALE[preset.scale] + "  ·  " +
                ((bits & 1024) != 0 ? "Native 60" : preset.smooth ? "Smooth 60" : "Original 30"));
        badge.setTextColor(PAPER);
        badge.setTextSize(13);
        badge.setPadding(dp(14), dp(8), dp(14), dp(8));
        badge.setBackground(tile(0xd2081824, 0x66e6c682));
        LayoutParams lp = new LayoutParams(-2, -2, Gravity.LEFT | Gravity.BOTTOM);
        lp.setMargins(dp(18), 0, dp(10), dp(16));
        left.addView(badge, lp);
    }

    private Path icon(Action action) {
        switch (action) {
            case RESUME: return line(6, 4, 20, 12, 6, 20, 6, 4);
            case CONTROLS:
                Path pad = line(8, 6, 16, 6);
                pad.quadTo(20, 6, 21, 12); pad.lineTo(22, 17);
                pad.quadTo(22, 22, 16, 15); pad.lineTo(8, 15);
                pad.quadTo(2, 22, 2, 17); pad.lineTo(3, 12); pad.quadTo(4, 6, 8, 6);
                pad.addPath(line(6, 11, 10, 11)); pad.addPath(line(8, 9, 8, 13));
                pad.addPath(line(15, 12, 15.2f, 12)); pad.addPath(line(17, 10, 17.2f, 10));
                return pad;
            case LEAVE: case END:
                Path door = line(10, 4, 4, 4, 4, 20, 10, 20);
                door.addPath(line(9, 12, 21, 12));
                door.addPath(line(16, 7, 21, 12, 16, 17));
                return door;
            case BACK:
                if (nav.page() == Page.CONTROLS) return line(4, 13, 9, 18, 20, 6);
                return line(20, 12, 4, 12, 11, 5, 4, 12, 11, 19);
            default: return null;
        }
    }

    private Button row(Action action, String label) {
        Path glyph = icon(action);
        Button b = new Button(getContext()) {
            final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas c) {
                super.onDraw(c);
                if (glyph == null) return;
                c.save();
                float scale = dp(22) / 24f;
                c.translate(dp(16), (getHeight() - dp(22)) * .5f);
                c.scale(scale, scale);
                p.setColor(action == Action.END ? 0xffffb69b : isActivated() ? 0xffffefbc : GOLD);
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeWidth(1.7f);
                p.setStrokeJoin(Paint.Join.ROUND);
                p.setStrokeCap(Paint.Cap.ROUND);
                c.drawPath(glyph, p);
                c.restore();
            }
        };
        b.setText(label);
        b.setAllCaps(false);
        b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        b.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        b.setTextSize(nav.page() == Page.CONTROLS ? 15 : 17);
        b.setTextColor(action == Action.END ? 0xffffc3af : PAPER);
        b.setStateListAnimator(null);
        b.setPadding(dp(glyph == null ? 16 : 50), dp(8), dp(12), dp(8));
        b.setMinHeight(dp(compact || nav.page() == Page.CONTROLS ? 48 : 56));
        b.setOnClickListener(v -> activate(action));
        b.setOnFocusChangeListener((v, focus) -> { if (focus) highlight(action); });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = dp(4);
        body.addView(b, lp);
        register(action, b);
        return b;
    }

    // The central diamond and gold rule remain sharp at every UI scale.
    private void rule() {
        View v = new View(getContext()) {
            final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas c) {
                float x = getWidth() * .5f, y = getHeight() * .5f;
                ink.setColor(0x9ee3c986);
                ink.setStrokeWidth(Math.max(1, dp(.8f)));
                c.drawLine(.15f*x, y, x-dp(9), y, ink);
                c.drawLine(x+dp(9), y, 1.85f*x, y, ink);
                c.save();
                c.rotate(45, x, y);
                ink.setColor(GOLD);
                c.drawRect(x-dp(3), y-dp(3), x+dp(3), y+dp(3), ink);
                c.restore();
            }
        };
        body.addView(v, -1, dp(compact ? 16 : 23));
    }

    public void open() { open(false); }

    public void open(boolean stickHeld) {
        nav.suppressHeldStick(stickHeld);
        requestApplyInsets();
        show(Page.PAUSE);
    }

    private void show(Page page) {
        nav.show(page, SystemClock.uptimeMillis());
        body.removeAllViews();
        rows.clear();
        left.removeAllViews();
        preview = null;
        if (page != Page.CONTROLS) crest();
        if (page == Page.PAUSE) graphicsBadge();
        String title = page == Page.PAUSE ? "Paused" : page == Page.CONFIRM ? "End this session?" : "Controls";
        setAccessibilityPaneTitle(title);
        TextView heading = text(body, title, page == Page.PAUSE ? 34 : 26, PAPER);
        heading.setTypeface(Typeface.SERIF);
        heading.setAccessibilityHeading(true);
        rule();
        if (page == Page.PAUSE) {
            row(Action.RESUME, "Resume");
            row(Action.CONTROLS, "Controls");
            rule();
            row(Action.LEAVE, "Return to launcher");
        } else if (page == Page.CONFIRM) {
            text(body, "You’ll return to the launcher and lose progress since your last in-game save.",
                    15, SOFT).setPadding(dp(4), dp(2), dp(4), dp(13));
            row(Action.BACK, "Stay paused");
            row(Action.END, "End session");
        } else {
            controls();
        }
        requestLayout();
        pane.scrollTo(0, 0);
        highlight(nav.current());
        (nav.current() == Action.MODE ? modes[mode] : rows.get(nav.current())).requestFocus();
    }

    private void controls() {
        LinearLayout sample = new LinearLayout(getContext());
        sample.setOrientation(LinearLayout.VERTICAL);
        sample.setGravity(Gravity.CENTER);
        sample.setPadding(dp(12), dp(16), dp(12), dp(16));
        sample.setBackgroundColor(0xa0061421);
        left.addView(sample, -1, -1);
        modeHint = text(sample, "", 14, PAPER);
        preview = new TouchOverlay(getContext(), settings, true, (pad, clear) -> {});
        sample.addView(preview, new LinearLayout.LayoutParams(-1, 0, 1));
        modePicker();
        sizeBar = slider(Action.SIZE, "Size", 85, 115, size);
        opacityBar = slider(Action.OPACITY, "Opacity", 25, 100, opacity);
        buzz = row(Action.HAPTICS, "");
        ab = row(Action.SWAP_AB, "");
        xy = row(Action.SWAP_XY, "");
        row(Action.BACK, "Done");
        updateControls();
    }

    private void modePicker() {
        LinearLayout line = new LinearLayout(getContext());
        line.setGravity(Gravity.CENTER_VERTICAL);
        line.setPadding(dp(16), dp(3), dp(4), dp(3));
        register(Action.MODE, line);
        body.addView(line, -1, -2);
        TextView title = text(line, "Touch", 15, PAPER);
        title.setGravity(Gravity.START);
        title.setLayoutParams(new LinearLayout.LayoutParams(0, -2, 1.25f));
        for (int i = 0; i < MODES.length; ++i) {
            final int position = i;
            Button b = modes[i] = new Button(getContext());
            b.setText(MODES[i]);
            b.setContentDescription("Touch controls, " + MODES[i]);
            b.setAllCaps(false);
            b.setTextSize(14);
            b.setStateListAnimator(null);
            b.setPadding(0, 0, 0, 0);
            b.setMinWidth(dp(48));
            b.setMinHeight(dp(48));
            b.setOnClickListener(v -> {
                if (nav.page() != Page.CONTROLS || finished) return;
                highlight(Action.MODE);
                mode = position;
                updateControls();
            });
            b.setOnFocusChangeListener((v, focus) -> { if (focus) highlight(Action.MODE); });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1);
            lp.leftMargin = dp(3);
            line.addView(b, lp);
        }
    }

    private void updateControls() {
        for (int i = 0; i < MODES.length; ++i) {
            boolean selected = i == mode;
            modes[i].setSelected(selected);
            modes[i].setTextColor(selected ? 0xff08202c : PAPER);
            modes[i].setBackground(tile(selected ? MINT : 0xff102937, selected ? GOLD : 0x55e6c682));
        }
        boolean enabled = mode != TouchOverlay.OFF;
        nav.touchEnabled(enabled);
        modeHint.setText(mode == TouchOverlay.AUTO ? "Auto hides touch controls when you use a controller."
                : mode == TouchOverlay.ON ? "Touch controls stay visible."
                : "Controller only. Use Android Back to pause.\n\nStart and Select still work as + and −.");
        preview.setVisibility(enabled ? VISIBLE : GONE);
        rows.get(Action.SIZE).setVisibility(enabled ? VISIBLE : GONE);
        rows.get(Action.OPACITY).setVisibility(enabled ? VISIBLE : GONE);
        buzz.setVisibility(enabled ? VISIBLE : GONE);
        preview.feedback(feedback);
        buzz.setText("Haptics     " + (feedback ? "On" : "Off"));
        ab.setText("Swap A/B on controller     " + (swapAB ? "On" : "Off"));
        xy.setText("Swap X/Y on controller     " + (swapXY ? "On" : "Off"));
    }

    private SeekBar slider(Action action, String name, int min, int max, int value) {
        LinearLayout line = new LinearLayout(getContext());
        line.setGravity(Gravity.CENTER_VERTICAL);
        register(action, line);
        line.setPadding(dp(16), 0, dp(12), 0);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.topMargin = dp(4);
        body.addView(line, lp);
        TextView label = text(line, name, 15, PAPER);
        label.setGravity(Gravity.START);
        label.setLayoutParams(new LinearLayout.LayoutParams(-2, -2));
        SeekBar bar = new SeekBar(getContext());
        line.addView(bar, new LinearLayout.LayoutParams(0, dp(48), 1));
        bar.setMax(max - min);
        bar.setProgress(value - min);
        bar.setThumbTintList(ColorStateList.valueOf(MINT));
        bar.setProgressTintList(ColorStateList.valueOf(MINT));
        bar.setKeyProgressIncrement(5);
        bar.setOnFocusChangeListener((v, focus) -> { if (focus) highlight(action); });
        TextView number = text(line, value + "%", 14, MINT);
        number.setLayoutParams(new LinearLayout.LayoutParams(-2, -2));
        number.setMinEms(3);
        number.setGravity(Gravity.END);
        bar.setContentDescription(name + ", " + value + "%");
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onStartTrackingTouch(SeekBar v) { highlight(action); }
            @Override public void onStopTrackingTouch(SeekBar v) {}
            @Override public void onProgressChanged(SeekBar v, int delta, boolean user) {
                int percent = delta + min;
                number.setText(percent + "%");
                v.setContentDescription(name + ", " + percent + "%");
                if (preview == null) return;
                if (action == Action.SIZE) {
                    size = percent;
                    preview.size(size);
                } else {
                    opacity = percent;
                    preview.opacity(opacity);
                }
            }
        });
        return bar;
    }

    private void applyControls() {
        if (mode == settings.getIntExtra(TouchOverlay.MODE, TouchOverlay.AUTO)
                && size == settings.getIntExtra(TouchOverlay.SIZE, 100)
                && opacity == settings.getIntExtra(TouchOverlay.OPACITY, 60)
                && feedback == settings.getBooleanExtra(TouchOverlay.HAPTICS, true)
                && swapAB == settings.getBooleanExtra(TouchOverlay.SWAP_AB, false)
                && swapXY == settings.getBooleanExtra(TouchOverlay.SWAP_XY, false)) return;
        settings.putExtra(TouchOverlay.MODE, mode).putExtra(TouchOverlay.SIZE, size)
                .putExtra(TouchOverlay.OPACITY, opacity).putExtra(TouchOverlay.HAPTICS, feedback)
                .putExtra(TouchOverlay.SWAP_AB, swapAB)
                .putExtra(TouchOverlay.SWAP_XY, swapXY);
        changed.run();
    }

    public void back() { activate(nav.back()); }

    private void activate(Action a) {
        if (finished || !rows.containsKey(a) || !nav.allowed(a, SystemClock.uptimeMillis())) return;
        highlight(a);
        switch (a) {
            case RESUME: finished = true; resume.run(); break;
            case LEAVE: show(Page.CONFIRM); break;
            case END: finished = true; exit.run(); break;
            case CONTROLS: show(Page.CONTROLS); break;
            case BACK:
                if (nav.page() == Page.CONTROLS) applyControls();
                show(Page.PAUSE);
                break;
            case HAPTICS: feedback = !feedback; updateControls(); break;
            case SWAP_AB: swapAB = !swapAB; updateControls(); break;
            case SWAP_XY: swapXY = !swapXY; updateControls(); break;
            case MODE: cycleMode(1); break;
            default: break;
        }
    }

    private void cycleMode(int direction) {
        mode = (mode + direction + MODES.length) % MODES.length;
        updateControls();
        modes[mode].requestFocus();
    }

    private void move(int direction, long time) {
        if (finished || !nav.step(direction, time)) return;
        Action a = nav.current();
        View target = rows.get(a);
        if (target == null) return;
        SeekBar bar = a == Action.SIZE ? sizeBar : a == Action.OPACITY ? opacityBar : null;
        if (direction == PauseNavigation.RIGHT || direction == PauseNavigation.LEFT) {
            int step = direction == PauseNavigation.RIGHT ? 1 : -1;
            if (a == Action.MODE) cycleMode(step);
            else if (bar != null) bar.incrementProgressBy(step * 5);
            else if (a == Action.HAPTICS) { feedback = step > 0; updateControls(); }
            else if (a == Action.SWAP_AB) { swapAB = step > 0; updateControls(); }
            else if (a == Action.SWAP_XY) { swapXY = step > 0; updateControls(); }
        } else {
            highlight(a);
            (a == Action.MODE ? modes[mode] : bar != null ? bar : target).requestFocus();
            target.requestRectangleOnScreen(new android.graphics.Rect(0, 0, target.getWidth(), target.getHeight()));
        }
    }

    public boolean handleKey(KeyEvent e) {
        int key = e.getKeyCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN && nav.acceptsPress(e.getDownTime());
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_UP: if (down) move(PauseNavigation.UP, e.getEventTime()); return true;
            case KeyEvent.KEYCODE_DPAD_DOWN: if (down) move(PauseNavigation.DOWN, e.getEventTime()); return true;
            case KeyEvent.KEYCODE_DPAD_LEFT: if (down) move(PauseNavigation.LEFT, e.getEventTime()); return true;
            case KeyEvent.KEYCODE_DPAD_RIGHT: if (down) move(PauseNavigation.RIGHT, e.getEventTime()); return true;
            case KeyEvent.KEYCODE_BUTTON_A:
            case KeyEvent.KEYCODE_DPAD_CENTER:
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_NUMPAD_ENTER:
            case KeyEvent.KEYCODE_SPACE:
            case KeyEvent.KEYCODE_BUTTON_B:
            case KeyEvent.KEYCODE_ESCAPE:
            case KeyEvent.KEYCODE_BACK:
            case KeyEvent.KEYCODE_BUTTON_MODE:
                if (down && e.getRepeatCount() == 0) nav.down(key);
                if (e.getAction() == KeyEvent.ACTION_UP && nav.up(key) && !e.isCanceled()) {
                    if (key == KeyEvent.KEYCODE_BUTTON_B || key == KeyEvent.KEYCODE_ESCAPE
                            || key == KeyEvent.KEYCODE_BACK || key == KeyEvent.KEYCODE_BUTTON_MODE) back();
                    else activate(nav.current());
                }
                return true;
            default: return KeyEvent.isGamepadButton(key);
        }
    }

    static boolean deflected(MotionEvent e) {
        return PauseNavigation.deflected(e.getAxisValue(MotionEvent.AXIS_X), e.getAxisValue(MotionEvent.AXIS_Y))
                || PauseNavigation.deflected(e.getAxisValue(MotionEvent.AXIS_HAT_X),
                    e.getAxisValue(MotionEvent.AXIS_HAT_Y));
    }

    public boolean handleMotion(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK)) return false;
        if (e.getActionMasked() == MotionEvent.ACTION_MOVE) {
            float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            if (x == 0 && y == 0) { x = e.getAxisValue(MotionEvent.AXIS_X); y = e.getAxisValue(MotionEvent.AXIS_Y); }
            move(nav.axis(x, y), e.getEventTime());
        }
        return true;
    }
}

package org.laststory.nativeport;

import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.hardware.input.InputManager;
import android.os.Build;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;

/** A transparent sibling of the SDL SurfaceView. Draw only on input changes. */
final class TouchOverlay extends View implements InputManager.InputDeviceListener {
    static final int AUTO = 0, ON = 1, OFF = 2;
    static final String PREFS = "touch", MODE = "touchMode", SIZE = "touchSize",
            OPACITY = "touchOpacity", HAPTICS = "touchFeedback",
            SWAP_AB = "controllerSwapAB", SWAP_XY = "controllerSwapXY";

    // SDL runs in :game. Pass a snapshot instead of sharing cached preferences between processes.
    static Intent configure(Context context, Intent launch) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        return launch.putExtra(MODE, prefs.getInt(MODE, AUTO))
                .putExtra(SIZE, prefs.getInt(SIZE, 100))
                .putExtra(OPACITY, prefs.getInt(OPACITY, 60))
                .putExtra(HAPTICS, prefs.getBoolean(HAPTICS, true))
                .putExtra(SWAP_AB, prefs.getBoolean(SWAP_AB, false))
                .putExtra(SWAP_XY, prefs.getBoolean(SWAP_XY, false));
    }

    interface Listener { void changed(TouchPad pad, boolean clear); }
    private static final int INK = 0x091722, PAPER = 0xf5f8f7, MINT = 0x87f2d9;
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final TouchPad pad = new TouchPad();
    private final boolean preview;
    private final Listener listener;
    private Runnable pause;
    void onPauseTap(Runnable callback) {
        pause = callback;
        pad.pauseEnabled = !preview && callback != null;
    }
    private final InputManager devices;
    private final int mode;
    private int size, opacity;
    private int safeL, safeT, safeR, safeB;
    private boolean haptics, hidden, waking, hardware;
    private float lastLX, lastLY, lastRX, lastRY;
    private int lastBits;

    TouchOverlay(Context context, Intent settings, boolean preview, Listener listener) {
        super(context);
        this.preview = preview;
        this.listener = listener;
        mode = settings.getIntExtra(MODE, AUTO);
        size = settings.getIntExtra(SIZE, 100);
        opacity = settings.getIntExtra(OPACITY, 60);
        haptics = settings.getBooleanExtra(HAPTICS, true);
        devices = (InputManager)context.getSystemService(Context.INPUT_SERVICE);
        ink.setTypeface(Typeface.create("sans-serif-medium", Typeface.BOLD));
        ink.setTextAlign(Paint.Align.CENTER);
        ink.setStrokeCap(Paint.Cap.ROUND);
        ink.setStrokeJoin(Paint.Join.ROUND);
        setFocusable(false);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        if (!preview) setOnApplyWindowInsetsListener((v, bars) -> {
            int l = 0, t = 0, r = 0, b = 0;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets insets = bars.getInsets(WindowInsets.Type.displayCutout()
                        | WindowInsets.Type.navigationBars() | WindowInsets.Type.mandatorySystemGestures());
                l = insets.left; t = insets.top; r = insets.right; b = insets.bottom;
            } else {
                android.view.DisplayCutout notch = bars.getDisplayCutout();
                if (notch != null) {
                    l = notch.getSafeInsetLeft(); r = notch.getSafeInsetRight();
                    t = notch.getSafeInsetTop(); b = notch.getSafeInsetBottom();
                }
            }
            if (l != safeL || r != safeR || t != safeT || b != safeB) {
                safeL = l; safeR = r; safeT = t; safeB = b;
                place();
            }
            return bars;
        });
    }

    void size(int percent) { size = percent; place(); }
    void opacity(int percent) { opacity = percent; invalidate(); }
    void feedback(boolean enabled) { haptics = enabled; }
    private void place() {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        reset();
        pad.layout(safeL, safeT, getWidth() - safeR, getHeight() - safeB,
                getResources().getDisplayMetrics().density, size);
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { place(); }
    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        if (!preview && mode == AUTO && devices != null) {
            devices.registerInputDeviceListener(this, null);
            scan();
        }
    }
    @Override protected void onDetachedFromWindow() {
        if (devices != null && !preview && mode == AUTO) devices.unregisterInputDeviceListener(this);
        reset();
        super.onDetachedFromWindow();
    }

    private void scan() {
        // Joystick alone can be a stylus or sensor. Require gamepad buttons too.
        boolean connected = false;
        for (int id : devices.getInputDeviceIds()) {
            InputDevice d = devices.getInputDevice(id);
            if (d == null || d.isVirtual() || !d.supportsSource(InputDevice.SOURCE_GAMEPAD)) continue;
            if (d.supportsSource(InputDevice.SOURCE_JOYSTICK)
                    || d.hasKeys(android.view.KeyEvent.KEYCODE_BUTTON_A)[0]) {
                connected = true; break;
            }
        }
        if (hardware != connected) { hardware = connected; hide(connected); }
    }
    @Override public void onInputDeviceAdded(int id) { scan(); }
    @Override public void onInputDeviceRemoved(int id) { scan(); }
    @Override public void onInputDeviceChanged(int id) { scan(); }

    void physicalInput() {
        if (!preview && mode == AUTO && !hidden && !waking) hide(true);
    }
    private void hide(boolean hide) {
        hidden = hide;
        reset();
    }
    void reset() {
        pad.clear();
        waking = false;
        publish(true);
        invalidate();
    }

    private void publish(boolean clear) {
        if (!clear && pad.buttons == lastBits && pad.left.dx == lastLX && pad.left.dy == lastLY
                && pad.right.dx == lastRX && pad.right.dy == lastRY) return;
        if (haptics && (pad.buttons & ~lastBits) != 0) {
            performHapticFeedback(Build.VERSION.SDK_INT >= 30
                    ? HapticFeedbackConstants.VIRTUAL_KEY : HapticFeedbackConstants.KEYBOARD_TAP);
        }
        lastBits = pad.buttons;
        lastLX = pad.left.dx; lastLY = pad.left.dy;
        lastRX = pad.right.dx; lastRY = pad.right.dy;
        listener.changed(pad, clear);
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_CANCEL) { reset(); return true; }
        if (action == MotionEvent.ACTION_DOWN) {
            if (event.isFromSource(InputDevice.SOURCE_MOUSE)) return false;
            if (hidden) { hide(false); waking = true; }
            else waking = false;
        }
        // The tap that brings the controls back must never also press a game button.
        if (waking) {
            if (action == MotionEvent.ACTION_UP) waking = false;
            return true;
        }
        int i = event.getActionIndex();
        switch (action) {
        case MotionEvent.ACTION_DOWN:
        case MotionEvent.ACTION_POINTER_DOWN:
            pad.down(event.getPointerId(i), event.getX(i), event.getY(i), !preview);
            break;
        case MotionEvent.ACTION_MOVE:
            for (int n = 0; n < event.getPointerCount(); n++)
                pad.move(event.getPointerId(n), event.getX(n), event.getY(n));
            break;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_POINTER_UP:
            if (pause != null && pad.pauseReleased(event.getPointerId(i), event.getX(i), event.getY(i))) {
                reset();
                pause.run();
                return true;
            }
            if (pad.up(event.getPointerId(i), event.getX(i), event.getY(i))) hide(true);
            break;
        default: return true;
        }
        publish(false);
        invalidate();
        return true;
    }

    private void paint(int rgb, float strength, float stroke) {
        ink.setColor(rgb | (Math.round(255 * Math.min(1, strength * opacity / 100)) << 24));
        ink.setStyle(stroke == 0 ? Paint.Style.FILL : Paint.Style.STROKE);
        ink.setStrokeWidth(stroke * pad.unit);
    }
    private void cap(Canvas c, float x, float y, float w, float h, float r, boolean down, boolean accent) {
        float u = pad.unit;
        paint(INK, .70f, 0);
        c.drawRoundRect(x - w - u, y - h, x + w + u, y + h + 2*u, r, r, ink);
        paint(down ? MINT : accent ? 0x288a80 : 0x223c4b, down ? 2f : .65f, 0);
        c.drawRoundRect(x - w, y - h, x + w, y + h, r, r, ink);
        paint(down ? PAPER : accent ? MINT : PAPER, down || accent ? 1.5f : 1, down ? 2.2f : 1.35f);
        c.drawRoundRect(x - w, y - h, x + w, y + h, r, r, ink);
    }
    private void stick(Canvas c, TouchPad.Stick s) {
        float u = pad.unit, r = s.radius;
        boolean held = s.owner != -1;
        paint(INK, .52f, 0);
        c.drawCircle(s.cx, s.cy, r, ink);
        paint(held ? MINT : PAPER, held ? 1.5f : .86f, 1.4f);
        c.drawCircle(s.cx, s.cy, r, ink);
        for (int n = 0; n < 4; n++) {
            c.drawLine(s.cx, s.cy - r + 5*u, s.cx, s.cy - r + 9*u, ink);
            c.rotate(90, s.cx, s.cy);
        }
        float x = s.cx + s.dx * r * .66f, y = s.cy - s.dy * r * .66f;
        paint(held ? MINT : PAPER, held ? 1.4f : .43f, 0);
        c.drawCircle(x, y, r * .456f, ink);
        paint(held ? PAPER : MINT, 1.25f, 1.5f);
        c.drawCircle(x, y, r * .456f, ink);
    }
    @Override protected void onDraw(Canvas c) {
        if (hidden || pad.unit <= 0) return;
        float u = pad.unit, s = u * pad.scale;
        stick(c, pad.left);
        stick(c, pad.right);
        for (TouchPad.Key key : pad.keys) {
            boolean held = (pad.buttons & key.bit) != 0, face = (key.bit & TouchPad.FACE) != 0;
            cap(c, key.x, key.y, key.w, key.h, face ? key.w : key.h * .76f, held, key.bit == TouchPad.A);
            paint(held ? INK : PAPER, 1.65f, 0);
            ink.setTextSize((face ? 21 : key.bit == TouchPad.MINUS || key.bit == TouchPad.PLUS ? 22 : 16) * s);
            c.drawText(key.label, key.x, key.y - (ink.ascent() + ink.descent()) * .5f, ink);
        }
        c.save();
        c.translate(pad.dpad.x, pad.dpad.y);
        for (int dir : TouchPad.DIRECTIONS) {
            boolean held = (pad.buttons & dir) != 0;
            cap(c, 0, -38*s, 18*s, 20*s, 8*s, held, false);
            paint(held ? INK : PAPER, 1.6f, 2.7f);
            path.rewind();
            path.moveTo(-6*s, -35*s); path.lineTo(0, -41*s); path.lineTo(6*s, -35*s);
            c.drawPath(path, ink);
            c.rotate(90);
        }
        c.restore();
        if (!preview) {
            c.save();
            c.translate(pad.hide.x, pad.hide.y);
            paint(INK, .67f, 0);
            c.drawRoundRect(-21*u, -14*u, 21*u, 14*u, 14*u, 14*u, ink);
            paint(PAPER, 1.28f, 1.6f);
            path.rewind();
            path.moveTo(-11*u, 0); path.quadTo(0, -13*u, 11*u, 0);
            path.quadTo(0, 13*u, -11*u, 0);
            c.drawPath(path, ink);
            c.drawCircle(0, 0, 2.3f*u, ink);
            c.restore();
            if (pause != null) {
                c.save();
                c.translate(pad.pause.x, pad.pause.y);
                paint(INK, .67f, 0);
                c.drawRoundRect(-21*u, -14*u, 21*u, 14*u, 14*u, 14*u, ink);
                paint(PAPER, 1.28f, 3*u);
                c.drawLine(-4*u, -6*u, -4*u, 6*u, ink);
                c.drawLine(4*u, -6*u, 4*u, 6*u, ink);
                c.restore();
            }
        }
    }
}

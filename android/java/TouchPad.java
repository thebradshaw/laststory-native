package org.laststory.nativeport;

/**
 * Screen geometry and pointer ownership, shared by the live preview and game.
 * No Android dependencies so input sequences can run on the host, too.
 */
final class TouchPad {
    // WiiKit's KPAD Classic bits. The game's own trigger / aiming filters run later.
    static final int UP = 1, LEFT = 2, ZR = 4, X = 8, A = 16, Y = 32, B = 64, ZL = 128,
            R = 0x200, PLUS = 0x400, MINUS = 0x1000, L = 0x2000, DOWN = 0x4000, RIGHT = 0x8000;
    static final int MOVE = -1, LOOK = -2, DPAD = -3, HIDE = -4, PAUSE = -5;
    static final int FACE = A | B | X | Y;
    static final int[] DIRECTIONS = {UP, RIGHT, DOWN, LEFT};

    static final class Key {
        final int bit;
        final String label;
        float x, y, w, h;   // centre and half extents
        Key(int bit, String label) { this.bit = bit; this.label = label; }
        void place(float cx, float cy, float width, float height) {
            x = cx; y = cy; w = width; h = height;
        }
    }
    final Key[] keys = {new Key(L, "L"), new Key(ZL, "ZL"), new Key(MINUS, "−"),
            new Key(R, "R"), new Key(ZR, "ZR"), new Key(PLUS, "+"),
            new Key(X, "X"), new Key(B, "B"), new Key(A, "A"), new Key(Y, "Y")};
    final Key dpad = new Key(DPAD, ""), hide = new Key(HIDE, ""), pause = new Key(PAUSE, "");
    boolean pauseEnabled;
    static final class Stick {
        int owner = -1;
        float x, y, cx, cy, radius, dx, dy;
        void place(float x, float y, float radius) {
            this.x = x; this.y = y; this.radius = radius;
            reset();
        }
        void reset() { owner = -1; cx = x; cy = y; dx = dy = 0; }
        boolean grab(int id, float px, float py) {
            if (owner >= 0 || squared(px - x, py - y) > radius * radius * 2.56f) return false;
            owner = id;
            // Let the ring follow the initial contact within a thumb's reach.
            float cap = radius * 0.46f;
            cx = x + clamp(px - x, -cap, cap);
            cy = y + clamp(py - y, -cap, cap);
            return true;
        }
        void move(float px, float py) {
            float u = (px - cx) / (radius * .79f), v = (cy - py) / (radius * .79f);
            float m = (float)Math.sqrt(squared(u, v));
            float f = m < .105f ? 0 : Math.min(1, (m - .105f) / .895f) / m;
            dx = u * f; dy = v * f;
        }
    }
    final Stick left = new Stick(), right = new Stick();
    float unit, scale;
    int buttons;
    // Android pointer IDs are stable, unlike pointer indices, and fit in 0..31.
    private final int[] owner = new int[32], bits = new int[32];
    private static float squared(float x, float y) { return x * x + y * y; }
    private static float clamp(float v, float lo, float hi) { return Math.max(lo, Math.min(v, hi)); }

    void layout(float l, float t, float r, float b, float density, int size) {
        clear();
        float w = Math.max(1, r - l), h = Math.max(1, b - t);
        unit = Math.min(Math.min(h / 360f, w / 598f), density * 1.26f);
        float u = unit;
        scale = clamp(size * .01f, .85f, 1.15f);
        float s = scale, cy = t + h * .44f, gap = (46 + (s - 1) * 28) * u;
        for (int side = 0; side < 2; side++) {
            float edge = side == 0 ? l : r, step = side == 0 ? u : -u;
            float top = t + 40 * u;
            keys[side * 3].place(edge + 49 * step, top, 30 * u * s, 19.5f * u * s);
            keys[side * 3 + 1].place(edge + 122 * step, top, 31 * u * s, 19.5f * u * s);
            keys[side * 3 + 2].place(edge + 192 * step, top, 24 * u * s, 17 * u * s);
        }
        dpad.place(l + 90 * u, cy, 57 * u * s, 57 * u * s);
        float x = r - 97 * u, radius = 26 * s * u;
        keys[6].place(x, cy - gap, radius, radius);
        keys[7].place(x + gap, cy, radius, radius);
        keys[8].place(x, cy + gap, radius * 1.07f, radius * 1.07f);
        keys[9].place(x - gap, cy, radius, radius);
        left.place(l + 110 * u, b - 77 * u, 54 * u * s);
        right.place(r - 162 * u, b - 74 * u, 46 * u * s);
        hide.place(l + w / 2 - (pauseEnabled ? 28 * u : 0), t + 30 * u, 25 * u, 23 * u);
        pause.place(l + w / 2 + 28 * u, t + 30 * u, 25 * u, 23 * u);
    }

    private int hit(float x, float y, boolean faceOnly) {
        float best = Float.MAX_VALUE;
        int key = 0;
        for (Key k : keys) {
            boolean face = (k.bit & FACE) != 0;
            if (faceOnly && !face) continue;
            float dx = Math.abs(x - k.x), dy = Math.abs(y - k.y), d = squared(dx, dy);
            float radius = Math.max(25 * unit, k.w + 5 * unit);
            if (face ? d > radius * radius : dx > radius || dy > Math.max(24 * unit, k.h + 4 * unit)) continue;
            if (d < best) { best = d; key = k.bit; }
        }
        return key;
    }

    private int direction(float x, float y) {
        float dx = (x - dpad.x) / dpad.w, dy = (y - dpad.y) / dpad.h;
        float ax = Math.abs(dx), ay = Math.abs(dy);
        if (Math.max(ax, ay) < .17f) return 0;
        int mask = 0;
        if (ax > .54f * ay) mask |= dx < 0 ? LEFT : RIGHT;
        if (ay > .54f * ax) mask |= dy < 0 ? UP : DOWN;
        return mask;
    }

    void down(int id, float x, float y, boolean canHide) {
        if (id < 0 || id >= owner.length || owner[id] != 0) return;
        int key = hit(x, y, false);
        if (key == 0) {
            if (squared(x - dpad.x, y - dpad.y) <= 1.21f * dpad.w * dpad.w) key = DPAD;
            else if (left.grab(id, x, y)) key = MOVE;
            else if (right.grab(id, x, y)) key = LOOK;
            else if (canHide && inHide(x, y)) key = HIDE;
            else if (canHide && pauseEnabled && inPause(x, y)) key = PAUSE;
        }
        owner[id] = key;
        move(id, x, y);
    }

    void move(int id, float x, float y) {
        if (id < 0 || id >= owner.length) return;
        int k = owner[id];
        if (k == MOVE || k == LOOK) (k == MOVE ? left : right).move(x, y);
        else if (k == DPAD) bits[id] = direction(x, y);
        else if (k > 0) {
            // Slide between face buttons. Captured shoulders remain held while aiming.
            int next = (k & FACE) == 0 ? k : hit(x, y, true);
            if (next == 0 && bits[id] != 0) {
                for (Key b : keys) if (b.bit == bits[id] && squared(x - b.x, y - b.y) < 2.2f * b.w * b.w)
                    next = bits[id];
            }
            bits[id] = next;
        } else return;
        combine();
    }

    private boolean inHide(float x, float y) {
        return Math.abs(x - hide.x) <= hide.w && Math.abs(y - hide.y) <= hide.h;
    }

    private boolean inPause(float x, float y) {
        return Math.abs(x - pause.x) <= pause.w && Math.abs(y - pause.y) <= pause.h;
    }

    boolean pauseReleased(int id, float x, float y) {
        return id >= 0 && id < owner.length && owner[id] == PAUSE && inPause(x, y);
    }

    boolean up(int id, float x, float y) {
        if (id < 0 || id >= owner.length) return false;
        boolean hideNow = owner[id] == HIDE && inHide(x, y);
        if (left.owner == id) left.reset();
        if (right.owner == id) right.reset();
        bits[id] = owner[id] = 0;
        combine();
        return hideNow;
    }

    private void combine() {
        buttons = 0;
        for (int value : bits) buttons |= value;
    }

    void clear() {
        java.util.Arrays.fill(owner, 0);
        java.util.Arrays.fill(bits, 0);
        buttons = 0; left.reset(); right.reset();
    }
}

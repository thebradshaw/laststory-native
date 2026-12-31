package org.laststory.nativeport;

/** Input state shared by touch, physical buttons and analog navigation. */
final class PauseNavigation {
    enum Page { PAUSE, CONTROLS, CONFIRM }
    enum Action { RESUME, CONTROLS, LEAVE, MODE, SIZE, OPACITY, HAPTICS, SWAP_AB, SWAP_XY, BACK, END }

    // A legacy keyboard or controller Back can be cancelled or repeated.
    // Android gesture callbacks, in contrast, signal only completed gestures.
    static final class OpenKey {
        private int pressed = -1;
        private long downTime;
        void clear() { pressed = -1; }
        void down(int code, long time, int repeat) {
            if (repeat == 0) { pressed = code; downTime = time; }
        }
        boolean up(int code, long time, boolean cancelled) {
            boolean open = !cancelled && code == pressed && downTime == time;
            clear();
            return open;
        }
    }

    private static final Action[] ROOT = {Action.RESUME, Action.CONTROLS, Action.LEAVE};
    private static final Action[] SETTINGS = {Action.MODE, Action.SIZE, Action.OPACITY, Action.HAPTICS, Action.SWAP_AB, Action.SWAP_XY, Action.BACK};
    private static final Action[] CONTROLLER = {Action.MODE, Action.SWAP_AB, Action.SWAP_XY, Action.BACK};
    private static final Action[] CONFIRM = {Action.BACK, Action.END};

    static final int UP = -1, DOWN = 1, LEFT = -2, RIGHT = 2;
    private Action[] items = ROOT;
    private int row, pressed, lastDirection;
    private boolean axisHeld;
    private long lastMove, opened;
    private Page page = Page.PAUSE;

    Page page() { return page; }
    Action current() { return items[row]; }
    Action back() { return page == Page.PAUSE ? Action.RESUME : Action.BACK; }

    void show(Page next, long now) {
        page = next;
        items = next == Page.CONFIRM ? CONFIRM : next == Page.CONTROLS ? SETTINGS : ROOT;
        row = pressed = lastDirection = 0;
        opened = now;
    }

    void cancelInput() {
        pressed = lastDirection = 0;
        axisHeld = false;
    }

    void touchEnabled(boolean enabled) {
        if (page != Page.CONTROLS) return;
        Action keep = current();
        items = enabled ? SETTINGS : CONTROLLER;
        row = 0;
        select(keep);
    }

    boolean acceptsPress(long downTime) { return downTime >= opened; }
    void suppressHeldStick(boolean held) { axisHeld = held; }
    static boolean deflected(float x, float y) { return Math.max(Math.abs(x), Math.abs(y)) >= .32f; }

    // A double tap on Return to launcher must not also confirm it.
    boolean allowed(Action action, long now) {
        return action != Action.END || (page == Page.CONFIRM && now - opened >= 350);
    }

    void select(Action action) {
        for (int i = 0; i < items.length; ++i)
            if (items[i] == action) {
                if (i != row) pressed = 0;
                row = i;
                return;
            }
    }

    void down(int key) { pressed = key; }
    boolean up(int key) {
        if (key != pressed) return false;
        pressed = 0;
        return true;
    }

    // A stick can be held while opening the menu. Never repeat through rows
    // or change a setting continuously until the stick returns to centre.
    int axis(float x, float y) {
        float strength = Math.max(Math.abs(x), Math.abs(y));
        if (!deflected(x, y)) axisHeld = false;
        if (strength < .64f || axisHeld) return 0;
        axisHeld = true;
        return Math.abs(x) > Math.abs(y) ? (x > 0 ? RIGHT : LEFT) : (y > 0 ? DOWN : UP);
    }

    boolean step(int direction, long time) {
        // Some controllers send both HAT motion and a DPAD press for one nudge.
        if (direction == 0 || (lastDirection == direction && time - lastMove < 70)) return false;
        lastMove = time;
        lastDirection = direction;
        pressed = 0;
        if (direction == UP || direction == DOWN)
            row = Math.max(0, Math.min(items.length - 1, row + direction));
        return true;
    }
}

package org.laststory.nativeport;

import org.laststory.nativeport.PauseNavigation.Action;
import org.laststory.nativeport.PauseNavigation.Page;
import static org.laststory.nativeport.PauseNavigation.*;

/** Exercise the menu's actual state machine without loading the Android runtime. */
public final class PauseNavigationTest {
    private static void check(boolean condition) {
        if (!condition) throw new AssertionError();
    }

    public static void main(String[] args) {
        OpenKey open = new OpenKey();
        open.down(4, 1, 0);
        check(!open.up(4, 1, true)); // cancelled
        open.down(4, 2, 1);
        check(!open.up(4, 2, false)); // repeat without initial press
        open.down(4, 3, 0);
        open.clear(); // lost focus
        check(!open.up(4, 3, false));
        open.down(4, 4, 0);
        open.down(4, 4, 1);
        check(open.up(4, 4, false) && !open.up(4, 4, false));
        open.down(4, 5, 0);
        check(!open.up(4, 4, false)); // orphan release
        PauseNavigation n = new PauseNavigation();
        final int a = 96, b = 97;
        n.show(Page.PAUSE, 0);
        check(n.current() == Action.RESUME && n.back() == Action.RESUME);
        check(!n.up(b));   // no orphan release after the user opens the menu
        n.step(UP, 10);
        check(n.current() == Action.RESUME);
        n.down(a);
        check(n.step(DOWN, 100) && n.current() == Action.CONTROLS);
        check(!n.up(a));   // changing the selection cancels a pending press
        check(!n.step(DOWN, 110) && n.current() == Action.CONTROLS); // DPAD + HAT
        n.down(a);
        check(n.up(a) && !n.up(a));
        n.show(Page.CONTROLS, 200);
        check(n.back() == Action.BACK && n.current() == Action.MODE);
        n.touchEnabled(false);
        long time = 240;
        for (Action row : new Action[]{Action.SWAP_AB, Action.SWAP_XY, Action.BACK}) {
            n.step(DOWN, time += 80);
            check(n.current() == row);
        }
        for (Action row : new Action[]{Action.SWAP_XY, Action.SWAP_AB, Action.MODE}) {
            n.step(UP, time += 80);
            check(n.current() == row);
        }
        n.touchEnabled(true);
        for (Action row : new Action[]{Action.SIZE, Action.OPACITY, Action.HAPTICS, Action.SWAP_AB, Action.SWAP_XY, Action.BACK}) {
            n.step(DOWN, time += 80);
            check(n.current() == row);
        }
        n.step(DOWN, 1500);
        check(n.current() == Action.BACK);
        n.select(Action.SIZE);
        n.step(RIGHT, 1600);
        check(n.current() == Action.SIZE);   // slider and touch focus stay in sync
        n.down(b);
        n.show(Page.PAUSE, 1700);
        check(!n.up(b) && n.current() == Action.RESUME);
        n.step(DOWN, 1800);
        n.step(DOWN, 1900);
        check(n.current() == Action.LEAVE && !n.allowed(Action.END, 1900));
        n.show(Page.CONFIRM, 2000);
        check(n.current() == Action.BACK && n.back() == Action.BACK);
        check(n.allowed(Action.BACK, 2000) && !n.allowed(Action.END, 2349));
        n.step(DOWN, 2400);
        check(n.current() == Action.END && n.allowed(Action.END, 2400));
        check(n.back() == Action.BACK);
        n.down(a);
        n.cancelInput();   // controller disconnected, app lost focus or screen locked
        check(!n.up(a));
        n.show(Page.PAUSE, 2600);
        check(n.axis(.1f, .15f) == 0);
        check(n.axis(-.2f, .8f) == DOWN);
        check(n.axis(-.2f, 1f) == 0);
        check(n.axis(-.2f, .4f) == 0);
        check(n.axis(-.2f, .7f) == 0);
        check(n.axis(0, 0) == 0);
        check(n.axis(-1, 0) == LEFT);
        n.cancelInput();
        check(n.axis(1, 0) == RIGHT);
        n.show(Page.CONTROLS, 2800);
        check(n.axis(1, 0) == 0);  // no repeat through a page change
        check(n.axis(0, 0) == 0 && n.axis(.1f, -.8f) == UP);
        n = new PauseNavigation();
        n.suppressHeldStick(deflected(0, 1));
        n.show(Page.PAUSE, 3000);
        check(!n.acceptsPress(2999) && n.acceptsPress(3001));
        check(n.axis(0, 1) == 0 && n.axis(.2f, .4f) == 0);
        check(n.axis(.1f, .05f) == 0 && n.axis(0, 1) == DOWN);
    }
}

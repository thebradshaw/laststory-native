package org.laststory.nativeport;

import java.util.Random;

/** No Android device needed. The game and preview use the same TouchPad. */
public final class TouchPadTest {
    private static void require(boolean ok, String why) {
        if (!ok) throw new AssertionError(why);
    }
    private static void checkLayout(int w, int h, int l, int b, float density, int size) {
        TouchPad p = new TouchPad();
        p.layout(l, 0, w, h - b, density, size);
        int[] expected = {0x2000, 0x80, 0x1000, 0x200, 4, 0x400, 8, 64, 16, 32};
        for (int i = 0; i < p.keys.length; i++) {
            TouchPad.Key k = p.keys[i];
            require(k.x - k.w > l && k.x + k.w < w && k.y > k.h && k.y + k.h < h - b, "safe area");
            for (int n = 0; n < 8; n++) {
                double a = Math.PI * n / 4;
                p.down(5, k.x + .84f * k.w * (float)Math.cos(a), k.y + .84f * k.h * (float)Math.sin(a), true);
                require(p.buttons == expected[i], "missed " + k.label);
                require(!p.up(5, k.x, k.y) && p.buttons == 0, "release");
            }
        }
        TouchPad.Key a = p.keys[8], y = p.keys[9], zl = p.keys[1];
        p.down(17, p.left.x, p.left.y, true);
        p.down(0, p.right.x, p.right.y, true);
        p.down(31, zl.x, zl.y, true);
        p.down(1, a.x, a.y, true);
        p.move(17, p.left.x, p.left.y - 2 * p.left.radius);
        p.move(0, p.right.x - p.right.radius, p.right.y);
        require(p.buttons == 0x90 && p.left.dy == 1 && p.right.dx == -1, "four pointer chord");
        p.move(1, y.x, y.y);
        require(p.buttons == 0xa0, "face slide");
        p.up(17, 0, 0); p.up(31, 0, 0);
        require(p.left.dy == 0 && p.right.dx == -1 && p.buttons == 0x20, "nonsequential releases");
        p.down(5, y.x, y.y, true);
        p.up(1, 0, 0);
        require(p.buttons == 0x20, "two pointers on one button");
        p.clear();
        require(p.left.owner == -1 && p.right.owner == -1 && p.buttons == 0 && p.right.dx == 0, "clear");
        p.pauseEnabled = true;
        p.layout(l, 0, w, h - b, density, size);
        require(p.pause.x - p.pause.w > p.hide.x + p.hide.w, "independent menu buttons");
        p.down(7, p.pause.x, p.pause.y, false);
        require(!p.pauseReleased(7, p.pause.x, p.pause.y), "preview cannot pause");
        p.up(7, 0, 0);
        p.down(31, a.x, a.y, true);
        p.down(7, p.pause.x, p.pause.y, true);
        require(p.buttons == 16 && p.pauseReleased(7, p.pause.x, p.pause.y), "pause while holding A");
        require(!p.pauseReleased(31, p.pause.x, p.pause.y), "only captured finger can pause");
        require(!p.pauseReleased(7, p.hide.x, p.hide.y) && !p.up(7, p.hide.x, p.hide.y), "drag cancels");
        p.clear();
        require(p.buttons == 0 && !p.pauseReleased(7, p.pause.x, p.pause.y), "no stale pause");
        float dx = p.dpad.x, dy = p.dpad.y, d = p.dpad.w * .6f;
        p.down(2, dx - d, dy, true);
        require(p.buttons == 2, "left");
        p.move(2, dx - d, dy - d);
        require(p.buttons == 3, "diagonal");
        p.move(2, dx, dy);
        require(p.buttons == 0, "dpad centre");
        p.move(2, dx + d, dy + d);
        require(p.buttons == 0xc000, "down right");
        p.clear();
        p.down(4, p.left.x, p.left.y, true);
        p.move(4, p.left.x + .05f * p.left.radius, p.left.y);
        require(p.left.dx == 0, "dead zone");
        p.move(4, p.left.x + .4f * p.left.radius, p.left.y);
        require(p.left.dx > .42f && p.left.dx < .48f, "analog movement");
        p.move(4, a.x, a.y);
        require(p.buttons == 0 && p.left.dx > 0 && p.left.dy > 0, "stick stays captured");
        p.clear();
        p.down(1, p.hide.x, p.hide.y, false);
        require(!p.up(1, p.hide.x, p.hide.y), "preview hide");
        p.down(1, p.hide.x, p.hide.y, true);
        require(p.up(1, p.hide.x, p.hide.y), "hide");
        p.down(1, p.hide.x, p.hide.y, true);
        require(!p.up(1, 0, 0), "hide drag");
        Random random = new Random(size);
        for (int n = 0; n < 5000; n++) {
            float x = random.nextFloat() * w, y0 = random.nextFloat() * h;
            int id = random.nextInt(32);
            switch (random.nextInt(3)) {
            case 0: p.down(id, x, y0, true); break;
            case 1: p.move(id, x, y0); break;
            default: p.up(id, x, y0);
            }
            require(Math.hypot(p.left.dx, p.left.dy) <= 1.00001 &&
                    Math.hypot(p.right.dx, p.right.dy) <= 1.00001, "stick magnitude");
            require((p.buttons & ~0xf6ff) == 0, "unexpected buttons");
        }
        for (int n = 31; n >= 0; n--) p.up(n, 0, 0);
        require(p.buttons == 0 && p.left.owner == -1 && p.right.owner == -1, "stuck input");
    }
    public static void main(String[] args) {
        for (int size : new int[]{85, 100, 115}) {
            checkLayout(3120, 1440, 108, 64, 3.5f, size);
            checkLayout(2340, 1080, 80, 42, 2.75f, size);
            checkLayout(1920, 1080, 0, 0, 2.5f, size);
            checkLayout(640, 360, 0, 0, 1, size);
            checkLayout(800, 360, 0, 0, 1, size);
            checkLayout(2048, 1536, 50, 40, 2, size);
        }
        System.out.println("PASS   18 touch layouts, stick, chords, D-pad and 90,000 pointer events");
    }
}

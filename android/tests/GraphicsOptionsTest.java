package org.laststory.nativeport;

public final class GraphicsOptionsTest {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError("Incorrect graphics options");
    }

    public static void main(String[] args) {
        GraphicsOptions preset = new GraphicsOptions(GraphicsOptions.PRESET_1080P60);
        check(preset.is1080p60() && preset.summary().equals("3×  ·  60 FPS"));
        check(preset.bloom == 0 && preset.effects == 0);
        GraphicsOptions defaults = new GraphicsOptions(0);
        check(defaults.scale == 0 && !defaults.smooth && defaults.bloom == 0 && defaults.effects == 0);
        check(defaults.encode() == 0 && defaults.summary().equals("1×  ·  30 FPS"));
        check(GraphicsOptions.SHADOWS == 64 && GraphicsOptions.NO_GRADING == 128
                && GraphicsOptions.SOFT_FOCUS == 256 && GraphicsOptions.HALF_RAYS == 512);
        String[] sizes = {"640×448", "960×672", "1280×896", "1600×1120", "1920×1344"};
        String[] pixels = {"1×", "2.25×", "4×", "6.25×", "9×"};
        for (int scale = 0; scale < 5; ++scale) {
            check(sizes[scale].equals(GraphicsOptions.dimensions(scale)));
            for (int mode = 0; mode < 2; ++mode)
                for (int bloom = 0; bloom < 3; ++bloom)
                    for (int flags = 0; flags < 16; ++flags) {
                        int bits = scale + mode * 8 + bloom * 16 + flags * 64;
                        GraphicsOptions saved = new GraphicsOptions(bits);
                        check(saved.scale == scale && saved.smooth == (mode != 0));
                        check(saved.pixelCost().equals(pixels[scale]));
                        check(saved.bloom == bloom && saved.effects == flags * 64);
                        check(saved.encode() == bits);
                        check(new GraphicsOptions(saved.encode()).encode() == bits);
                        check(saved.is1080p60() == (scale == 4 && mode == 1));
                        saved.apply1080p60();
                        check(saved.is1080p60() && saved.scale == 4 && saved.smooth);
                        check(saved.effects == flags * 64 && saved.bloom == bloom);
                        check(saved.encode() == ((bits & ~15) | 12));
                        GraphicsOptions restored = new GraphicsOptions(saved.encode());
                        check(restored.is1080p60());
                        restored.apply1080p60();
                        check(restored.encode() == saved.encode());
                    }
        }
        check(new GraphicsOptions(-1).encode() == 0);
        check(new GraphicsOptions(0x400 | 5 | 0x30 | 8 | 0x100).encode() == 0x108);
        check(new GraphicsOptions(0x3ff).encode() == 0x3c8);
        defaults.scale = 2;
        defaults.smooth = true;
        defaults.bloom = 1;
        defaults.effects = GraphicsOptions.NO_GRADING | GraphicsOptions.HALF_RAYS;
        check(defaults.encode() == 666);
        check(defaults.summary().equals("2×  ·  60 FPS"));
        defaults.scale = 8;
        defaults.bloom = -1;
        defaults.effects = 1;
        check(defaults.encode() == 8);
    }
}

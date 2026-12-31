package org.laststory.nativeport;

/** Saved independently of the performance switches. Also passed to the game process. */
final class GraphicsOptions {
    static final String KEY = "graphics";
    static final String[] SCALE = {"1×", "1.5×", "2×", "2.5×", "3×"};
    static final String[] BLOOM = {"100%", "50%", "Off"};
    static final int SCALE_3X = 4;
    static final int PRESET_1080P60 = SCALE_3X | 8;
    static final int SHADOWS = 64, NO_GRADING = 128, SOFT_FOCUS = 256, HALF_RAYS = 512;
    private static final int EFFECTS = SHADOWS | NO_GRADING | SOFT_FOCUS | HALF_RAYS;
    private static final String[] PIXELS = {"1×", "2.25×", "4×", "6.25×", "9×"};

    int scale, bloom, effects;
    boolean smooth;

    GraphicsOptions(int bits) {
        if (bits < 0) bits = 0;
        scale = index(bits & 7, SCALE.length);
        smooth = (bits & 8) != 0;
        bloom = index((bits >> 4) & 3, BLOOM.length);
        effects = bits & EFFECTS;
    }

    private static int index(int value, int length) {
        return value >= 0 && value < length ? value : 0;
    }

    int encode() {
        return index(scale, SCALE.length) | (smooth ? 8 : 0)
                | (index(bloom, BLOOM.length) << 4) | (effects & EFFECTS);
    }

    void apply1080p60() {
        scale = SCALE_3X;
        smooth = true;
    }

    boolean is1080p60() { return scale == SCALE_3X && smooth; }

    // The visible 640 × 448 image is a crop of the 640 × 528 EFB.
    static String dimensions(int step) {
        int halves = 2 + step;
        return (320 * halves) + "×" + (224 * halves);
    }

    String pixelCost() { return PIXELS[scale]; }
    String summary() { return SCALE[scale] + "  ·  " + (smooth ? "60" : "30") + " FPS"; }
}

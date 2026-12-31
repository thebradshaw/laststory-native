package org.laststory.nativeport;

import java.io.File;
import java.io.FileOutputStream;

/** Package a host GX trace with the same exporter as the Android launcher. */
public class TraceFixture {
    public static void main(String[] args) throws Exception {
        File root = new File(args[0]);
        TraceArchive capture = TraceArchive.inspect(root);
        boolean weapon = args.length > 1 && args[1].equals("weapon");
        if (capture.pictures != (weapon ? 23 : 12) || !capture.thumbnails ||
                capture.weaponFrames != (weapon ? 12 : 0)) throw new AssertionError();
        for (boolean images : new boolean[]{false,true}) {
            try (FileOutputStream out = new FileOutputStream(new File(root, images ? "visual.zip" : "timing.zip"))) {
                TraceArchive.write(root, out, capture.session, images, weapon ? "0.42" : "0.23", "Mesa GX fixture", 0);
            }
        }
    }
}

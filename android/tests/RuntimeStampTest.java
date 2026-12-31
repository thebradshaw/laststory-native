package org.laststory.nativeport;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;

final class BuildVariant {
    static final String RUNTIME = "test-revision-29";
}

public final class RuntimeStampTest {
    public static void main(String[] args) throws Exception {
        File game = new File(args[0], "game");
        Files.createDirectory(game.toPath());
        Path marker = game.toPath().resolve(RuntimeStamp.NAME);
        // Upgrading 0.28 and interruption part-way through an update.
        assert !RuntimeStamp.current(game);
        Files.writeString(marker, "test-revision-28");
        assert !RuntimeStamp.current(game);
        RuntimeStamp.record(game);
        assert RuntimeStamp.current(game);
        Files.writeString(marker, "short");
        assert !RuntimeStamp.current(game);
        RuntimeStamp.record(game);
        assert RuntimeStamp.current(game);
        Path outside = Files.writeString(Path.of(args[0], "other"), BuildVariant.RUNTIME);
        Files.delete(marker);
        Files.createSymbolicLink(marker, outside);
        assert !RuntimeStamp.current(game);
        RuntimeStamp.record(game);
        assert RuntimeStamp.current(game) && !Files.isSymbolicLink(marker);
        assert Files.readString(outside).equals(BuildVariant.RUNTIME);
        assert game.list().length == 1;
        System.out.println("PASS   Device runtime revision, stale and interrupted upgrades, private stamp replacement");
    }
}

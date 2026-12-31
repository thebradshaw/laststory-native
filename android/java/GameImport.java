package org.laststory.nativeport;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;

import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.FileVisitResult;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.zip.CRC32;

/** A single worker per launcher process. No Activity or View is retained. */
final class GameImport {
    enum Stage { CHECKING, IMPORTING, INITIAL, COMPILING, REPAIRING, REBUILDING, TRANSFER, RETRY, IDLE }

    static final class Status {
        final Stage stage;
        final boolean ready, busy, importing, compiling;
        final String message;
        final int percent; // -1 for indeterminate stages.

        Status(Stage stage, boolean ready, String message, int percent) {
            this.stage = stage;
            this.ready = ready;
            this.busy = stage != Stage.RETRY && stage != Stage.IDLE;
            this.compiling = stage == Stage.INITIAL || stage == Stage.COMPILING ||
                    stage == Stage.REPAIRING || stage == Stage.REBUILDING;
            this.importing = compiling || stage == Stage.IMPORTING;
            this.message = message;
            this.percent = percent;
        }

        boolean checkingInstall() { return stage == Stage.CHECKING || stage == Stage.REPAIRING; }
    }

    private static GameImport instance;

    static synchronized GameImport get(Context context) {
        if (instance == null) instance = new GameImport(context.getApplicationContext());
        return instance;
    }

    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final ContentResolver resolver;
    private static final long WORK_SPACE = BuildVariant.DEVICE ? WiiKitCompiler.RESERVE : 32L << 20;
    private final File filesDir, game, staging, previous, apk, bin;
    private final UndubFiles undub;
    private final TexturePack textures;
    private final byte[] buffer = new byte[512 * 1024];
    private volatile boolean cancelled;
    private volatile Status status;
    private boolean ready, retry;

    private GameImport(Context app) {
        resolver = app.getContentResolver();
        filesDir = app.getFilesDir();
        apk = new File(app.getApplicationInfo().sourceDir);
        bin = new File(app.getApplicationInfo().nativeLibraryDir);
        game = new File(filesDir, "game");
        undub = new UndubFiles(filesDir);
        textures = new TexturePack(filesDir);
        File work = new File(app.getFilesDir(), "game-import");
        staging = new File(work, "next");
        previous = new File(work, "previous");
        recheck();
    }

    Status status() { return status; }
    void cancel() { cancelled = true; }

    private void finish(String message) {
        status = new Status(retry ? Stage.RETRY : Stage.IDLE, ready, message, -1);
    }

    // A fast presence check on the launcher thread. The game process also
    // verifies the sealed library before loading it, even after a warm start.
    synchronized boolean ensureCache() {
        if (!status.ready || status.busy) return false;
        if (!BuildVariant.DEVICE || (AotIntegrity.present(game) && RuntimeStamp.current(game))) return true;
        recheck();
        return false;
    }

    synchronized void retryCompilation() {
        if (status.stage == Stage.RETRY) recheck();
    }

    private void recheck() {
        cancelled = false;
        status = new Status(Stage.CHECKING, false, "Checking local files…", -1);
        worker.execute(() -> {
            ready = retry = false;
            String message = null;
            // Optional content cannot prevent the US game from launching.
            boolean voiceRecoveryFailed = false;
            try { undub.recover(); }
            catch (IOException ignored) { voiceRecoveryFailed = true; }
            boolean textureRecoveryFailed = false;
            try { textures.recover(); }
            catch (IOException ignored) { textureRecoveryFailed = true; }
            try {
                recover();
                if (game.exists()) {
                    validate(game);
                    verifyComplete(game);
                    if (BuildVariant.DEVICE) {
                        retry = true;
                        // A valid library can contain an older renderer. Keep
                        // it intact until an updated library is ready to install.
                        if (!RuntimeStamp.current(game) && AotIntegrity.present(game)) {
                            try {
                                message = replaceRuntime(Stage.REPAIRING);
                            } finally {
                                try { remove(staging); } catch (IOException ignored) { /* next startup */ }
                            }
                        } else {
                            message = prepareCode(game, Stage.REPAIRING);
                        }
                        retry = false;
                    }
                    ready = true;
                    if (voiceRecoveryFailed) message = "Could not recover Japanese voices. Check storage and retry.";
                    if (textureRecoveryFailed) message = "Could not recover HD textures. Check storage and retry.";
                }
            } catch (Exception e) {
                message = problem(e);
            }
            synchronized (this) {
                // A picker result may already be queued after process recreation.
                if (status.checkingInstall()) finish(message);
            }
        });
    }

    // Explicit rebuilds use a fresh private directory so the compiler sees
    // no cache. Leave the installed code intact until the new pair is sealed.
    synchronized void rebuild() {
        if (!BuildVariant.DEVICE || status.busy || (!status.ready && status.stage != Stage.RETRY)) return;
        cancelled = false;
        status = new Status(Stage.REBUILDING, false, "Preparing the ARM64 compiler…", -1);
        worker.execute(() -> {
            String message;
            try {
                recover();
                validate(game);
                message = replaceRuntime(Stage.REBUILDING);
                ready = true;
                retry = false;
            } catch (Exception e) {
                message = problem(e);
            } finally {
                try { remove(staging); } catch (IOException ignored) { /* retry at startup */ }
            }
            finish(message);
        });
    }

    private String replaceRuntime(Stage phase) throws IOException {
        for (String name : new String[]{"sys/main.dol", "files/LastWorld.sel"}) {
            Path path = staging.toPath().resolve(name);
            Files.createDirectories(path.getParent());
            Files.copy(game.toPath().resolve(name), path);
        }
        String result = prepareCode(staging, phase);
        checkCancelled();
        // Commit the revision last. An interruption leaves a stale revision
        // or mismatched pair that the launcher will rebuild on its next start.
        ready = false;
        retry = true;
        for (String name : new String[]{AotIntegrity.IMAGE, AotIntegrity.IMAGE + ".mac", RuntimeStamp.NAME})
            Files.move(staging.toPath().resolve(name), game.toPath().resolve(name),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        return result;
    }

    private String prepareCode(File root, Stage phase) throws IOException {
        if (!BuildVariant.DEVICE) return null;
        checkCancelled();
        if (phase != Stage.REPAIRING)
            status = new Status(phase, false, "Preparing the ARM64 compiler…", -1);
        long start = SystemClock.elapsedRealtime();
        try {
            String result = CachedCompiler.prepare(apk, bin, filesDir, root, phase == Stage.REBUILDING, (done, total) -> {
                checkCancelled();
                long sec = (SystemClock.elapsedRealtime() - start) / 1000;
                String step = done == -2 ? "Linking cached ARM64 code"
                        : done == -1 ? "Checking the ARM64 cache"
                        : done == 0 ? "Translating your game with WiiKit"
                        : done == total ? "Verifying compiled code"
                        : done == total - 1 ? "Linking ARM64 code"
                        : "Compiling ARM64 code   ·   " + (done - 1) + " of " + (total - 2) + " files";
                String message = String.format(Locale.ROOT, "%s   ·   %d:%02d elapsed", step, sec / 60, sec % 60);
                int pct = done > 0 && total > 0 ? Math.min(99, (int)(100.0 * done / total)) : -1;
                synchronized (this) {
                    if (phase == Stage.REPAIRING && !status.checkingInstall()) return;
                    status = new Status(phase, false, message, pct);
                }
            });
            if (!AotIntegrity.present(root)) throw new IOException("Compiled game files are missing.");
            RuntimeStamp.record(root);
            return result;
        } catch (LinkageError error) {
            throw new IOException("Could not start WiiKit. Reinstall the complete APK.", error);
        }
    }

    // Queue on the same worker that validates and replaces imports. A recreated
    // launcher can receive a picker result while the startup check is still running.
    private interface ExportWriter {
        String write(OutputStream stream) throws IOException;
    }

    void exportInputs(Uri destination) {
        export(destination, "Saving static build inputs…", stream -> {
            if (!ready) throw new IOException("No verified game is installed.");
            validate(game);
            GameFiles.writeBuildInputs(game, stream);
            return "Saved the two static build inputs. Keep the ZIP private.";
        });
    }

    void exportTrace(Uri destination, String version, long session, boolean withScenes) {
        export(destination, "Saving gameplay trace…", stream -> {
            TraceArchive trace = TraceArchive.write(filesDir, stream, session, withScenes, version, android.os.Build.MODEL,
                    android.os.Build.VERSION.SDK_INT);
            return "Saved a ZIP with frame timings" + (trace.motion ? " and motion samples" : "")
                    + (withScenes ? ", including game thumbnails." : ".")
                    + (trace.weaponFrames > 0 ? " Weapon motion included."
                            : trace.weaponRequested ? " Weapon motion unavailable." : "");
        });
    }

    void exportShadow(Uri destination, long session) {
        export(destination, "Saving shadow replay…", stream -> {
            ShadowArchive.write(filesDir, stream, session);
            return "Shadow replay saved as a ZIP.";
        });
    }

    private interface FileTask {
        String run() throws IOException;
    }

    private void export(Uri destination, String label, ExportWriter writer) {
        transfer(label, "Export failed. Close the game and retry in a writable local folder.", () -> {
            try (OutputStream stream = resolver.openOutputStream(destination, "wt")) {
                if (stream == null) throw new IOException("Cannot open selected document.");
                return writer.write(stream);
            }
        });
    }

    void backupSaves(Uri destination) {
        export(destination, "Backing up saves…", stream -> {
            try (SaveArchive saves = new SaveArchive(filesDir)) {
                saves.write(stream);
                return "Saves backed up. Keep the file somewhere safe.";
            }
        });
    }

    void restoreSaves(Uri source) {
        if (source == null) throw new IllegalArgumentException("Missing backup");
        transfer("Checking save backup…", "Could not restore. Check the backup file and storage, then retry.", () -> {
            try (SaveArchive saves = new SaveArchive(filesDir)) {
                InputStream input = resolver.openInputStream(source);
                if (input == null) throw new IOException("Cannot open selected backup.");
                saves.restore(input);
                return "Saves restored. Play will use the new saves.";
            }
        });
    }

    void undoRestore() {
        transfer("Recovering earlier saves…", "Could not recover earlier saves. Check storage and retry.", () -> {
            try (SaveArchive saves = new SaveArchive(filesDir)) {
                saves.undo();
                return "Earlier saves restored.";
            }
        });
    }

    boolean hasUndub() { return undub.installed(); }
    boolean useUndub() { return undub.enabled(); }

    void setUndub(boolean enabled) {
        transfer("Changing voices…", "Could not change voices. Check storage and retry.", () -> {
            undub.setEnabled(enabled);
            return (enabled ? "Japanese" : "English") + " voices selected for regular Play.";
        });
    }

    void removeUndub() {
        transfer("Removing Japanese voices…", "Could not remove Japanese voices. Check storage and retry.", () -> {
            // The runtime opens disc files on demand, including after a pause.
            try (SaveArchive lock = new SaveArchive(filesDir)) { undub.remove(); }
            return "Japanese voices removed. Regular Play will use English voices.";
        });
    }

    boolean hasTextures() { return textures.installed(); }
    boolean useTextures() { return textures.enabled(); }
    String textureSummary() { return textures.summary(); }

    void setTextures(boolean enabled) {
        transfer("Changing textures…", "Could not change textures. Check storage and retry.", () -> {
            textures.setEnabled(enabled);
            return (enabled ? "HD" : "Original") + " textures selected for regular Play.";
        });
    }

    void removeTextures() {
        transfer("Removing HD textures…", "Could not remove HD textures. Check storage and retry.", () -> {
            try (SaveArchive lock = new SaveArchive(filesDir)) { textures.remove(); }
            return "HD texture pack removed. Regular Play will use the original textures.";
        });
    }

    void importUndub(Uri tree) { importAddon(tree, false); }
    void importTextures(Uri tree) { importAddon(tree, true); }

    private synchronized void importAddon(Uri tree, boolean hd) {
        if (status.busy && !status.checkingInstall()) return;
        cancelled = false;
        progress(hd ? "Checking HD textures…" : "Checking Japanese voice files…", -1);
        worker.execute(() -> {
            String message;
            try (SaveArchive lock = new SaveArchive(filesDir)) {
                if (!ready) throw new IOException("Import your US game first.");
                if (tree == null || !ContentResolver.SCHEME_CONTENT.equals(tree.getScheme())
                        || !DocumentsContract.isTreeUri(tree))
                    throw new IOException(hd ? "Select an extracted texture folder." : "Select an extracted UNDUB folder.");
                PackTree files = new PackTree(tree, hd ? TexturePack.MAX_ENTRIES : UndubFiles.MAX_ENTRIES);
                String root = DocumentsContract.getTreeDocumentId(tree);
                UndubFiles.Progress updates = new UndubFiles.Progress() {
                    @Override public void update(String text, int percent) { progress(text, percent); }
                    @Override public void check() throws IOException { checkCancelled(); }
                };
                if (hd) {
                    textures.install(files, root, updates);
                    message = "HD textures enabled for regular Play. " + textures.summary();
                } else {
                    undub.install(files, root, updates);
                    message = "Japanese voices installed and enabled for regular Play.";
                }
            } catch (LinkageError error) {
                message = hd ? "Could not start the texture reader."
                        : "Could not start the patch reader. Try a prepared PC undub folder.";
            } catch (IOException e) {
                message = problem(e);
            } catch (RuntimeException e) {
                message = "Cannot read the selected folder. Choose a local folder and retry.";
            }
            finish(message);
        });
    }

    // Only read through the picker's temporary grant. The game process
    // never needs the URI or access to shared storage.
    private final class PackTree implements UndubFiles.Tree {
        private final Uri tree;
        private final int limit;
        PackTree(Uri tree, int limit) { this.tree = tree; this.limit = limit; }

        @Override public List<UndubFiles.Entry> list(String id) throws IOException {
            List<UndubFiles.Entry> entries = new ArrayList<>();
            Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
            try (Cursor cursor = resolver.query(children, COLUMNS, null, null, null)) {
                if (cursor == null) throw new IOException("Cannot list the selected folder.");
                while (cursor.moveToNext()) {
                    checkCancelled();
                    if (entries.size() >= limit)
                        throw new IOException("Too many files in the selected folder.");
                    entries.add(new UndubFiles.Entry(cursor.getString(0), cursor.getString(1),
                            Document.MIME_TYPE_DIR.equals(cursor.getString(2)),
                            cursor.isNull(3) ? -1 : cursor.getLong(3)));
                }
                if (cursor.getExtras().getBoolean(DocumentsContract.EXTRA_LOADING))
                    throw new IOException("The folder is still loading. Wait for it to finish and retry.");
            }
            return entries;
        }

        @Override public InputStream open(String id) throws IOException {
            return resolver.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id));
        }
    }

    private synchronized void transfer(String label, String failure, FileTask operation) {
        if (status.busy && !status.checkingInstall()) return;
        status = new Status(Stage.TRANSFER, false, label, -1);
        worker.execute(() -> {
            String message;
            try {
                message = operation.run();
            } catch (SaveArchive.Problem | ShadowArchive.Problem error) {
                message = error.getMessage();
            } catch (Exception error) {
                message = failure;
            }
            finish(message);
        });
    }

    synchronized void start(Uri source, boolean rvz) {
        if (status.busy && !status.checkingInstall()) return;
        cancelled = false;
        progress(rvz ? "Checking the RVZ image…" : "Reading the selected folder…", -1);
        worker.execute(() -> {
            String message = null;
            try {
                recover();
                if (!staging.mkdirs()) throw new IOException("Cannot create a private import folder.");
                if (rvz) {
                    extract(source);
                    validate(staging);
                } else {
                    new Copy(source).run();
                }
                checkCancelled();
                progress("Checking the disc file table…", 99);
                verifyComplete(staging);
                checkCancelled();
                // Replacements must compile before displacing a working installation.
                // With no previous install, retain the verified game on interruption
                // so a compilation retry never needs another multi-GB extraction.
                boolean first = BuildVariant.DEVICE && !game.exists();
                if (BuildVariant.DEVICE && !first) message = prepareCode(staging, Stage.COMPILING);
                checkCancelled();
                progress("Installing the verified copy…", 100);
                if (game.exists() && !game.renameTo(previous))
                    throw new IOException("Could not move the previous copy. Please retry.");
                if (!staging.renameTo(game)) {
                    if (previous.exists() && !previous.renameTo(game)) {
                        ready = false;
                        throw new IOException("The previous copy is safe. Restart the app to restore it.");
                    }
                    throw new IOException("Could not install the new copy. Please retry.");
                }
                if (first) {
                    ready = false;
                    retry = true;
                    message = prepareCode(game, Stage.INITIAL);
                }
                ready = true;
                retry = false;
                remove(previous);
            } catch (Exception e) {
                message = problem(e);
                try { remove(staging); } catch (IOException ignored) { /* next startup retries */ }
            }
            finish(message);
        });
    }

    private static String problem(Exception e) {
        if (e instanceof SecurityException) return "Access expired. Select your RVZ or folder again.";
        String reason = e.getMessage();
        if (reason != null && reason.contains("ENOSPC")) return "Storage is full. Free space and retry.";
        if (!(e instanceof IOException) || reason == null || reason.length() > 180)
            return "Could not import the game. Check file access and available storage.";
        return reason;
    }

    private void progress(String message, int percent) {
        status = new Status(Stage.IMPORTING, false, message, percent);
    }

    private void checkCancelled() throws IOException {
        if (cancelled) throw new IOException(status.compiling ? "Compilation cancelled." : "Import cancelled.");
    }

    private static IOException spaceError(long bytes) {
        if (bytes < 0 || bytes > Long.MAX_VALUE - WORK_SPACE) return new IOException("Invalid game size.");
        return new IOException("Installation needs " + size(bytes + WORK_SPACE) + " free in internal storage.");
    }

    // RVZ readers need random access. Keep the read-only document descriptor
    // open until the native call finishes, including cancellation and errors.
    private void extract(Uri source) throws IOException {
        checkCancelled();
        try (ParcelFileDescriptor image = resolver.openFileDescriptor(source, "r")) {
            if (image == null) throw new IOException("Could not open the RVZ. Choose the file again.");
            try {
                Os.lseek(image.getFileDescriptor(), 0, OsConstants.SEEK_SET);
            } catch (ErrnoException error) {
                throw new IOException("Copy the RVZ to local storage or an SD card, then select it there.", error);
            }
            RvzImport.extract(image.getFd(), staging, new RvzImport.Listener() {
                private long updated;

                @Override public void progress(long done, long total) throws IOException {
                    checkCancelled();
                    long now = SystemClock.elapsedRealtime();
                    if (done > 0 && done != total && now - updated < 180) return;
                    long free = staging.getUsableSpace();
                    if (done == 0 && total > free - WORK_SPACE) throw spaceError(total);
                    if (free < 16L * 1024 * 1024)
                        throw new IOException("Storage is full. Free space and retry.");
                    int pct = total > 0 ? Math.min(99, (int) (100.0 * done / total)) : -1;
                    GameImport.this.progress("Extracting RVZ   ·   " + size(done)
                            + (total > 0 ? " of " + size(total) : ""), pct);
                    updated = now;
                }
            });
        } catch (LinkageError error) {
            throw new IOException("The RVZ reader could not start. Reinstall the full portable APK.", error);
        }
    }

    private static String size(long bytes) {
        return String.format(Locale.US, "%.2f GB", bytes / 1e9);
    }

    private static void verifyComplete(File root) throws IOException {
        // ios_init reads both files directly from the root at boot.
        File ticket = new File(root, "ticket.bin"), tmd = new File(root, "tmd.bin");
        if (!ticket.isFile() || ticket.length() < 0x2a4 || !tmd.isFile() || tmd.length() < 0x1e4)
            throw new IOException("Missing or incomplete ticket.bin or tmd.bin. Select the original RVZ or a complete extraction.");
        GameFiles.verify(root);
    }

    // A process kill can interrupt either rename. Recover before cleaning the staging area.
    private void recover() throws IOException {
        if (previous.exists() && !game.exists() && !previous.renameTo(game))
            throw new IOException("Cannot restore the previous copy. Free storage and retry.");
        remove(staging);
        remove(previous);
    }

    private void remove(File dir) throws IOException {
        if (dir != staging && dir != previous) throw new IllegalArgumentException();
        if (!dir.exists()) return;
        // walkFileTree never follows symlinks without FOLLOW_LINKS.
        Files.walkFileTree(dir.toPath(), new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path path, BasicFileAttributes attributes)
                    throws IOException {
                Files.delete(path);
                return FileVisitResult.CONTINUE;
            }

            @Override public FileVisitResult postVisitDirectory(Path path, IOException error)
                    throws IOException {
                if (error != null) throw error;
                Files.delete(path);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    private static final String[] REQUIRED = {
        "sys/boot.bin", "sys/main.dol", "sys/fst.bin", "sys/bi2.bin",
        "sys/apploader.img", "files/LastWorld.sel", "ticket.bin", "tmd.bin"
    };

    private void validate(File folder) throws IOException {
        for (String path : REQUIRED) {
            File file = new File(folder, path);
            if (!file.isFile() || file.length() == 0)
                throw new IOException("Missing or empty " + path + ". Select a complete US RVZ or game folder.");
        }
        byte[] id = new byte[6];
        try (DataInputStream in = new DataInputStream(new FileInputStream(new File(folder, REQUIRED[0])))) {
            in.readFully(id);
        }
        if (!"SLSEXJ".equals(new String(id, StandardCharsets.US_ASCII)))
            throw new IOException("This version requires the US release (SLSEXJ).");
        CRC32 crc = new CRC32();
        try (InputStream in = new FileInputStream(new File(folder, REQUIRED[1]))) {
            int n;
            while ((n = in.read(buffer)) != -1) crc.update(buffer, 0, n);
        }
        if (crc.getValue() != 0x4eea8b72L)
            throw new IOException("Unexpected main.dol. Select an unmodified US copy.");
    }

    private static final String[] COLUMNS = {
        Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
        Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE
    };

    private static final class Source {
        final String id, path;
        final long bytes;
        Source(String id, String path, long bytes) {
            this.id = id;
            this.path = path;
            this.bytes = bytes;
        }
    }

    private final class Copy {
        private final Uri tree;
        private final Set<String> directories = new HashSet<>();
        private final List<Source> required = new ArrayList<>(), others = new ArrayList<>();
        private long total, transferred, updated;
        private int entries, completed;
        private boolean knownSize = true;

        Copy(Uri tree) { this.tree = tree; }

        void run() throws IOException {
            if (!DocumentsContract.isTreeUri(tree)) throw new IOException("Select an extracted folder.");
            scan(DocumentsContract.getTreeDocumentId(tree), "", 0);
            if (required.size() != REQUIRED.length) {
                for (String path : REQUIRED) {
                    boolean found = false;
                    for (Source file : required) if (file.path.equals(path)) found = true;
                    if (!found) throw new IOException("Missing " + path + ". Select the US folder containing sys/ and files/.");
                }
            }
            if (total > staging.getUsableSpace() - WORK_SPACE) throw spaceError(total);
            // Check the identifying files before copying the bulk of the disc.
            for (Source source : required) copy(source);
            validate(staging);
            for (Source source : others) copy(source);
        }

        private void scan(String id, String prefix, int depth) throws IOException {
            checkCancelled();
            if (depth > 48 || !directories.add(id)) throw new IOException("Invalid folder structure.");
            Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
            Set<String> names = new HashSet<>();
            List<Source> children = new ArrayList<>();
            try (Cursor cursor = resolver.query(uri, COLUMNS, null, null, null)) {
                if (cursor == null) throw new IOException("Cannot list this folder.");
                while (cursor.moveToNext()) {
                    checkCancelled();
                    String child = cursor.getString(0), name = cursor.getString(1);
                    boolean dir = Document.MIME_TYPE_DIR.equals(cursor.getString(2));
                    if (depth == 0) {
                        boolean include = dir ? "sys".equals(name) || "files".equals(name) || "disc".equals(name)
                                : "ticket.bin".equals(name) || "tmd.bin".equals(name) || "cert.bin".equals(name);
                        if (!include) continue;
                    }
                    if (child == null || name == null || name.isEmpty() || name.equals(".") ||
                            name.equals("..") || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 ||
                            name.indexOf('\0') >= 0 || !names.add(name))
                        throw new IOException("The selected folder has unsafe or duplicate file names.");
                    if (++entries > 150000) throw new IOException("Too many entries for a game folder.");
                    String path = prefix + name;
                    if (dir) {
                        children.add(new Source(child, path, 0));
                    } else {
                        long bytes = cursor.isNull(3) ? -1 : cursor.getLong(3);
                        if (bytes < 0) knownSize = false;
                        else total = Math.addExact(total, bytes);
                        boolean first = false;
                        for (String key : REQUIRED) if (path.equals(key)) first = true;
                        (first ? required : others).add(new Source(child, path, bytes));
                    }
                }
                if (cursor.getExtras().getBoolean(DocumentsContract.EXTRA_LOADING))
                    throw new IOException("The folder is still loading. Wait for it to finish and retry.");
            }
            // Close the parent Cursor before descending into another provider query.
            for (Source child : children) {
                checkCancelled();
                if (!new File(staging, child.path).mkdir()) throw new IOException("Cannot recreate a game directory.");
                scan(child.id, child.path + "/", depth + 1);
            }
        }

        private void copy(Source source) throws IOException {
            checkCancelled();
            Uri uri = DocumentsContract.buildDocumentUriUsingTree(tree, source.id);
            File file = new File(staging, source.path);
            long written = 0;
            try (InputStream input = resolver.openInputStream(uri);
                 FileOutputStream output = new FileOutputStream(file)) {
                if (input == null) throw new IOException("Could not open a selected file.");
                int n;
                while ((n = input.read(buffer)) != -1) {
                    checkCancelled();
                    output.write(buffer, 0, n);
                    written += n;
                    transferred += n;
                    long now = SystemClock.elapsedRealtime();
                    if (now - updated >= 180) {
                        if (staging.getUsableSpace() < 16L * 1024 * 1024)
                            throw new IOException("Storage is full. Free space and retry.");
                        int pct = knownSize && total > 0 ? Math.min(99, (int) (100.0 * transferred / total)) : -1;
                        progress(size(transferred) + (pct < 0 ? " copied" : " of " + size(total)) +
                                "   ·   File " + (completed + 1) + " of " + (required.size() + others.size()), pct);
                        updated = now;
                    }
                }
            }
            if (source.bytes >= 0 && written != source.bytes)
                throw new IOException("A file changed or was cut short. Please retry.");
            completed++;
        }
    }
}

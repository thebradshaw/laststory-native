# Moving regular saves between Android installations

Use **Manage saves** on the launcher home screen to back up your progress or move it to another device. This option appears once the game is installed.

**Updating from 0.44 through 0.5.1 to 0.5.2?** [Install the update in place](device/README.md#installation). The app reads the same saves automatically. No export, restore or conversion is required. Switching voices or texture packs also keeps your regular saves.

**Before uninstalling or clearing app data**, export any saves you want to keep. Both actions delete the app’s local saves.

**Moving to another device?** Import and compile the game on the new device, then restore your saves. Import any Japanese voice patch or HD texture pack separately. Keep the game on your original device until you’ve checked your progress.

## Back up

1. Save in the game through regular **Play** and exit to the launcher.
2. Choose **Manage saves → Back up saves**.
3. Pick a private destination outside the app. Wait for **Saves backed up** before closing the launcher. Keep the `.tlssave` file private.

A cancelled or failed export can leave an incomplete document in the selected folder. Keep the last working backup. A launcher backup contains only this US title’s regular saves, system save and banner. The disc, keys, shaders, traces, launcher settings, trial progress and benchmark runs stay out of the backup.

## Restore

1. If the destination app has no game installed, import your own US game. If you already have saves there, make a separate backup first.
2. Choose **Manage saves → Restore from backup**. Select a `.tlssave` file you created and confirm the replacement. A restore replaces the whole set of regular saves, including slots missing from the backup.
3. Open **Play** and check your progress before removing the old installation or its backups.

**Undo last restore** swaps the current saves with one previous local set when available. This includes any new progress since the restore. Another restore can replace the previous set. Uninstalling the app removes both local sets. A separately exported backup stays at its chosen destination.

## Compatibility and testing

The format is specific to this launcher and the US release `SLSEXJ`. It accepts no file paths from the archive. A SHA-256 checksum detects accidental corruption. It cannot establish who created a file or whether a game will accept each save. Use only your own trusted backups.

The launcher uses Android’s document picker and a private staging directory. The game and save transfers take the same exclusive file lock. A process interrupted during installation leaves the old directory available for automatic recovery on the next launch or save operation. Save transfers exclude the benchmark and experimental Native 60 save folders.

Run `python3 -m unittest discover -s android/tests -p test_save_archive.py` from the checkout with a JDK. Synthetic tests cover the archive format, malformed input, foreign files, rollback, locking and interrupted replacements. The release check on a phone still requires saving, restoring, loading a known slot and undoing the restore.

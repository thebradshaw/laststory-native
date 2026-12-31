# Japanese voices on Android

Japanese voices with English subtitles are available from 0.45 onwards. You supply the game and the UNDUB v1.2 patch. English voices are the default. Switching voices keeps your regular saves.

Thanks to the creators of *The Last Story UNDUB v1.2* for the original Wii patch. **Vibe Slop Studios** and contributors added the [SETUP installer](https://github.com/thebradshaw/laststory-native/blob/6d0d6e52b1106e3023b72117ee125711361c5a50/setup/work.cpp#L301-L359) and [file overlay](https://github.com/thebradshaw/laststory-native/blob/6d0d6e52b1106e3023b72117ee125711361c5a50/docs/60fps.md#build-55-the-undub-patch-and-the-battle-start-label) to the PC port. **JS-linger** adapted that work for Android so you can install the patch directly on your device.

[Update to 0.5.2 in place](../device/README.md#update-in-place) to keep your installed game, voice selection and saves. The launcher can reuse a valid ARM64 cache.

## Install the patch

1. Open the launcher and wait for **Play**. On a fresh installation, import your unmodified US game first.
2. Allow about **2.5 GB of additional internal storage** for the installed patch, plus room for your source folder. For a replacement, keep enough space for both copies until it finishes.
3. Open **Settings → Japanese voices → Choose folder**. Select one of the folders below using the Android file picker.
4. Keep the launcher open until it says the voices are enabled. Choose **Play**.

| If you have | Folder to select |
| --- | --- |
| An unpacked UNDUB v1.2 patch | The folder that contains `data`, or `data` itself. It must contain `UNDUB/files/sound`, `movie_xdelta`, `pack_xdelta/NA` and `preload_xdelta/NA` under `data`. Extract any nested archives first. |
| A patch installed by PC SETUP | Copy the complete `undub` folder to your device and select it. Its `files` folder must contain `sound`, `movie`, `pack` and `preload`. |

You can delete the external patch copy after the import succeeds. The launcher uses a private copy. It never runs an executable from the patch. The US game, original RVZ and saves stay separate. The patch also changes some English text, including character names.

## Switch voices

Return to the launcher, open **Settings → Japanese voices** and choose English or Japanese voices. The selection applies the next time you choose **Play**. Switching does not require importing or compiling the game again.

The [game language setting](../../README.md#game-language) is independent of this switch. The patch replaces some of the game’s text archives. French and Spanish text with the patch enabled still need in-game testing.

**Remove patch** deletes the private copy and restores English voices. **Replace patch** stages a new copy first. If validation fails or you cancel, the installed copy and previous voice choice are preserved. Regular **Play** keeps your voice selection during [shadow replay capture](../device/README.md#character-shadows). Benchmarks, diagnostics, the two **Record** modes and **Test Native 60** use the original game files.

## Check playback

Listen to the same spoken line in the opening scene in both languages. Check movie audio, character names and subtitle timing. Restart the app and confirm it remembers your selection. Host tests use synthetic data and cannot confirm in-game playback.

## Implementation

The importer accepts replacements for existing US disc paths. It checks the sound archive, 18 movie replacements and the file pairs for `pack/filesystem` and `preload/boot`. It copies prepared files or decodes VCDIFF deltas against the installed game. A completed folder becomes active through a private directory rename. WiiKit reads `WIIKIT_OVERLAY` in the game process and updates the virtual disc file table to account for replacement sizes.

Run `bash android/tests/source.sh` on Linux with a JDK and CMake for the synthetic tests. These include a compressed multi-window delta, interrupted replacements, invalid inputs and voice switching.

### Offline decoder sources

`decoders.tar.xz` contains verbatim source files from the following revisions. The archive hash is checked in [rvz_codecs.py](../rvz_codecs.py). Its licences are copied to the APK’s `assets/rvz-licenses.txt`.

- [xdelta3](https://github.com/jmacd/xdelta/tree/3422850e9f60639e9bc4c70d081430967550ad1d/xdelta3), Apache 2.0. The `xd3/` directory contains the main C file, the public and internal headers, decoder dependencies and LICENSE. The build excludes the CLI and encoder.
- [XZ Embedded](https://github.com/tukaani-project/xz-embedded/tree/52f2742ffcc8e19ad8fed94c03b8b16337b28bd0), 0BSD. The `xz/` directory contains COPYING, `linux/include/linux/xz.h`, `userspace/xz_config.h` and the decoder sources and headers from `linux/lib/xz/`.

The Android-specific `xdelta3-lzma.h` adapter uses XZ Embedded to preserve the three independent compressed streams across delta windows. The decoder supports plain, DJW and LZMA sections.

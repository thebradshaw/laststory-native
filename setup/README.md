# SETUP

The launcher: from the player's own disc image to the game's title screen, in the look of that screen.
It is a program of its own and holds nothing of the game's.

- `main.cpp`: the screens (SDL3's renderer; every shape is drawn by the program), pad, keyboard and mouse.
- Archives: `.7z` by `tools/7zr.exe`, others by Windows' own tar. 7zr is 7-Zip 23.01's Alone7z (GNU LGPL), built with mingw from
  Ubuntu's `7zip` source package; only the `tex1_*` files are taken out of a texture pack, and one with links in it is refused.
- Texture packs: `watch_downloads` looks into the Downloads folder while the UHD pack's page is open in the browser. To try it:
  `SETUP_DOWNLOADS=folder`.
- `work.cpp`: checks and unpacks the disc image (nodtool), applies the undub patch (its own xdelta3),
  reads and writes `settings.txt`, and starts the game with the same arguments and environment as `without-setup/2-play.bat`.
  A new setting goes in `kSettings` and in `start_game` here, and in `without-setup/2-play.bat`.
- `music/`: `make-music.py` holds the piece (notes, instruments, hall) and writes it as a .wav, from a checkout of
  VSCO 2 CE (CC0). `setup.ogg` is that: `ffmpeg -i out.wav -c:a libvorbis -q:a 4 setup.ogg`. It goes round without a
  gap. `SETUP_MUSIC=0` in `settings.txt`, M, the pad's Y or the note in the corner silence it.
- `soundtrack.cpp`: the Soundtrack page, the last of the settings' pages. It lists the game's music that it finds in
  the unpacked disc (`game/files/sound/stream/BGM_*.brstm`, by the names in `kKnown`, in that order; the titles are the
  port's own), decodes a piece whole on a thread (DSP-ADPCM, well under a second) and plays it on a sound stream of its
  own: through its loop twice (short ones to about 90 s), fading out, then the next. SETUP's own music waits meanwhile.
  Nothing of the game's is in the program.
- `fonts/`: Cormorant SC and Jura (SIL Open Font License). `stb_truetype.h`: Sean Barrett, public domain.

Build (SDL3 3.2 or later; a static SDL3 gives one file with nothing beside it):

    cmake -G Ninja -S setup -B build/setup [-DCMAKE_TOOLCHAIN_FILE=mingw.cmake -DSDL3_DIR=...]
    ninja -C build/setup

The file is `The Last Story Launcher[.exe]`, not SETUP: Windows takes programs named setup for installers, and
virus scanners look harder at them (docs/release.md, Virus scanners). Its pages still say SETUP.

It expects to lie next to `bin/`, `tools/`, `config/`, `fonts/` and `settings.txt`, as in the test package.

**Passing over to the game.** The launcher fades to an empty pale screen, the same as the game's title has
before its letters come, stays in front, and starts the game with its window in the same place
(`WIIKIT_WINDOW_AT`, `--window`). The game makes the file `WIIKIT_READY_FILE` when it first shows a picture that
bright; the launcher then fades itself out and hides.
Page and music fade out and there is a second of silence before the game is started at all: its title music begins
some seconds before its picture. It stays until the game ends, to say so if that was an error.

**Trying it without a player.** `SETUP_SCRIPT="2:Return;3:pada;5:dropfile.iso;9:quit"` presses keys (SDL's names),
pad buttons (`pad` + SDL's name) or drops a file at those seconds; `SDL_AUDIO_DRIVER=disk` records the sound (Linux);
`SETUP_SHOTS=folder` saves a picture before each (black under Wine: photograph the screen there).

## Building the game

In a release there is a `kit/` folder and no `bin/wiiboot`. After the disc is unpacked, `work::build_program` runs
`kit/build-game.py` with the kit's own Python and shows its progress ("Building the game"); its output goes to
`build-log.txt`. Until `bin/built.txt` names the same kit as `kit/version.txt`, the menu offers "Build the game" in place
of "Play". Without a `kit/` folder nothing changes. See docs/release.md.

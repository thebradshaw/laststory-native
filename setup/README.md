# SETUP

The launcher: from the player's own disc image to the game's title screen, in the look of that screen.
It is a program of its own and holds nothing of the game's.

- `main.cpp`: the screens (SDL3's renderer; every shape is drawn by the program), pad, keyboard and mouse.
- `work.cpp`: checks and unpacks the disc image (nodtool), applies the undub patch (its own xdelta3),
  reads and writes `settings.txt`, and starts the game with the same arguments and environment as `2-play.bat`.
  A new setting goes in `kSettings` and in `start_game` here, and in `2-play.bat`.
- `music/`: `make-music.py` holds the piece (notes, instruments, hall) and writes it as a .wav, from a checkout of
  VSCO 2 CE (CC0) and MuseScore's General soundfont (MIT, for its public-domain grand piano; needs fluidsynth). `setup.ogg` is that: `ffmpeg -i out.wav -c:a libvorbis -q:a 4 setup.ogg`. It goes round without a
  gap. `SETUP_MUSIC=0` in `settings.txt`, M, the pad's Y or the note in the corner silence it.
- `fonts/`: Cormorant SC and Jura (SIL Open Font License). `stb_truetype.h`: Sean Barrett, public domain.

Build (SDL3 3.2 or later; a static SDL3 gives one file with nothing beside it):

    cmake -G Ninja -S setup -B build/setup [-DCMAKE_TOOLCHAIN_FILE=mingw.cmake -DSDL3_DIR=...]
    ninja -C build/setup

It expects to lie next to `bin/`, `tools/`, `config/`, `fonts/` and `settings.txt`, as in the test package.

**Passing over to the game.** The launcher fades to an empty pale screen, the same as the game's title has
before its letters come, stays in front, and starts the game with its window in the same place
(`WIIKIT_WINDOW_AT`, `--window`). The game makes the file `WIIKIT_READY_FILE` when it first shows a picture that
bright; the launcher then fades itself out and hides. Its music gives way earlier, when the game makes the file
`WIIKIT_SOUND_FILE`: that is its first sound, and the title music begins some seconds before the picture. It stays until the game ends, to say so if that was an error.

**Trying it without a player.** `SETUP_SCRIPT="2:Return;3:pada;5:dropfile.iso;9:quit"` presses keys (SDL's names),
pad buttons (`pad` + SDL's name) or drops a file at those seconds; `SDL_AUDIO_DRIVER=disk` records the sound (Linux);
`SETUP_SHOTS=folder` saves a picture before each (black under Wine: photograph the screen there).

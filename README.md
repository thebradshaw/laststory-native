<h1 align="center">The Last Story: Native PC Port</h1>

<p align="center">Mistwalker's 2012 Wii JRPG, running natively on Windows at 60 or 120 fps, up to 4K, with Xbox controls, HD textures and a new launcher.<br>Made by Vibe Slop Studios.</p>

<p align="center">
  <a href="https://github.com/thebradshaw/laststory-native/releases/download/v1.2/TheLastStory-1.2-windows-x64.zip"><img alt="Download for Windows" src="https://img.shields.io/badge/Download-Windows%20(x64)-8a6d3b?style=for-the-badge&logo=windows&logoColor=white" height="44"></a>
  &nbsp;
  <a href="https://github.com/thebradshaw/laststory-native/releases/download/v1.2/TheLastStory-1.2-linux-x64-experimental.tar.gz"><img alt="Download for Linux and Steam Deck (experimental)" src="https://img.shields.io/badge/Download-Linux%20%26%20Steam%20Deck%20(experimental)-555555?style=for-the-badge&logo=linux&logoColor=white" height="44"></a>
</p>
<p align="center"><a href="https://github.com/thebradshaw/laststory-native/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/thebradshaw/laststory-native?label=latest%20release&style=flat-square"></a></p>

<p align="center"><img alt="The title screen: a purple night sky with shooting stars" src="docs/screenshots/title-night-sky.jpg" width="820"></p>

**To play:** download, unzip, run `The Last Story Launcher` (it opens on SETUP), choose your disc image and press Play. The first time, SETUP unpacks your disc and builds the game from it on your PC, which takes a few minutes (about 5 on a 4-core PC) and needs 7 GB free. After that, Play goes straight to the title screen.

**You need your own copy of the game.** No game code, data, pictures or sound are in this repository or its downloads. Everything comes from your own disc image of the **USA** release (game ID `SLSEXJ`) or the **European** one (`SLSP01`, experimental), as `.wbfs`, `.iso` or `.rvz`. SETUP checks the image before it uses it. Either disc plays in English, French, Spanish, German, Italian or Japanese (*Settings, Extras, Game language*). The Japanese disc (`SLSJ01`) is not supported yet.

A fan project, not affiliated with or endorsed by Mistwalker, AQ Interactive, Nintendo or XSEED. The Last Story is a trademark of its owners.

Needs 64-bit Windows 10 or 11 and a graphics card with OpenGL 4.5. The programs are not signed, so Windows may warn the first time: choose *More info*, then *Run anyway*. The Linux and Steam Deck version is new and has not been played on real hardware yet, so it may not be stable. Older versions are on the [releases page](../../releases).

| | |
|---|---|
| ![Yurick's fire spell explodes behind Zael in the opening cave](docs/screenshots/battle-fire.jpg) | ![Dagran and Syrenne fighting Reptids in the cave hall](docs/screenshots/battle-hall.jpg) |
| Battle: Yurick's fire spell | Dagran and Syrenne against the Reptids |
| ![Zael in close-up in a story scene](docs/screenshots/zael-close-up.jpg) | ![Central Plaza in Lazulis City](docs/screenshots/central-plaza.jpg) |
| Story scenes | Lazulis City, Central Plaza |
| ![A canal bridge and half-timbered houses in Lazulis City](docs/screenshots/canal-bridge.jpg) | ![The tavern, light falling through the window](docs/screenshots/tavern.jpg) |
| The canals of Lazulis | The tavern |

## What's new compared with the Wii

**Picture**

- **Smooth 60 frames a second**, with the game's original speed and timing unchanged.
- **120 fps** on screens of 120 Hz or more. *Automatic* picks 60 or 120 to suit your screen.
- **Up to 4K.** The internal resolution follows your screen and gives way in small steps where the graphics card can't keep up, so the frame rate stays steady on handhelds such as the ROG Ally. AMD FidelityFX upscaling and edge smoothing when the picture is smaller than the screen.
- **Bloom control:** the glow around bright things at 100%, 50% or off.
- **The Dolphin wiki's visual fixes as settings:** high-quality shadows everywhere, colour grading off, softer depth of field, half-strength light shafts.
- **Shaders prepared before you play**, so the first visit to a place doesn't stutter.
- **HD textures (beta):** SETUP finds the popular UHD texture pack for you and unpacks it, or takes any Dolphin-format pack you already have.

**Controls**

- **Xbox pad layout,** translated from the Classic Controller: A confirms and B cancels (or the Wii's layout by position, if you prefer).
- **Button pictures for your pad:** Xbox or PlayStation, in prompts, texts and the tutorials' films.
- **An exit menu on Home (or Esc)** in the style of the game's own Options screen, steered with the pad.
- **Smoother aiming:** the camera eases into and out of aiming. While aiming the crossbow, RB fires and A looks closer.

**Sound and comfort**

- **Six languages:** English, French, Spanish, German, Italian or Japanese texts, from either disc.
- **Cheats, if you want them:** nine switches in SETUP, from full health to more experience. All off by default.
- **Japanese voices:** point SETUP at the undub patch and switch between English and Japanese in one click. Your disc image is never changed.
- **No wrist-strap screen or loading notices** (both can come back), and a smaller copyright line and BATTLE START label.
- **HDR (Windows, experimental, off by default):** on an HDR screen, lamps, sun and glow shine brighter than white.
- **Save states:** F5 keeps the game exactly where it is, F8 goes back to it, also after closing the game. For the controller, choose your own buttons in SETUP.
- **Achievements**: 37 of the port's own (the story, battles, headshots, steals, gold, time played), kept on your PC with no account, listed on SETUP's Achievements page. Details: `docs/achievements.md`.
- **RetroAchievements** (optional, casual mode): sign in once on SETUP's Achievements page, and The Last Story's achievement set unlocks as you play. It needs a full .iso or .rvz of your disc: most .wbfs files leave out the part RetroAchievements recognises discs by. Details: `docs/retroachievements.md`.
- **Battle hints once per battle**, if you like (off by default): some spoken hints repeat every few seconds until you act on them.
- **Faster, smoother loading:** the disc is read beside the game instead of in its way.

**The SETUP launcher**

An original launcher in the style of the game's title screen, with its own music, that walks you through adding your disc, the texture pack and Japanese voices, holds every setting, has a Soundtrack page that plays the game's music from your own disc, and fades to white straight into the game's title. It works with a pad, the keyboard or the mouse.

| | |
|---|---|
| ![SETUP's first page](docs/screenshots/setup-title.jpg) | ![SETUP's menu](docs/screenshots/setup-menu.jpg) |
| SETUP | Its menu |
| ![The Vaulting tutorial with the Xbox pad, A lit](docs/screenshots/tutorial-xbox.jpg) | ![SETUP's effects settings](docs/screenshots/setup-settings.jpg) |
| Xbox buttons in the tutorials | Settings, Effects page |
| ![Basic Fighting tutorial with Xbox buttons](docs/screenshots/tutorial-fighting.jpg) | ![The castle hall with the blue save light](docs/screenshots/castle-hall.jpg) |
| Tutorials and texts | The castle hall |

![Bloom at 100%, 50% and off](docs/screenshots/bloom.jpg)
<p align="center"><i>Bloom at 100%, 50% and off</i></p>

<p align="center"><a href="https://buymeacoffee.com/chrisbradshaw"><img alt="Buy me a coffee" src="docs/coffee.svg" width="400"></a></p>

## Status

Version 1.2. Played from the start through the castle town on Windows PCs and a ROG Ally; nobody has played it to the end on this port yet, so please report anything that breaks. Known open points: the city market can slow down at 120 fps, and the Options screen still draws a Classic Controller. Every setting, with its default, is in the package's `README.txt` and in SETUP.

## How it works

A native port, built by static recompilation: the game's PowerPC code is translated to C++ and compiled for your PC, running on a replacement for the Wii's hardware. No emulator runs while you play. Because that translated code comes from the disc, it is made on your own PC from your own copy and is never shipped. The 60 fps work is described build by build in `docs/60fps.md`, and Linux in `docs/linux.md`.

## Built on

- **[pc-thelaststory](https://github.com/vs-sr-dev/pc-thelaststory)** by Samuele Voltan (MIT):
  the port's names, hooks and game layer in `tools/`, and its notes in `docs/upstream/`.
  It reaches Chapter 1 on the European disc.
- **[wiikit](https://github.com/vs-sr-dev/wiikit)** (MIT), the game-agnostic Wii toolkit,
  as a submodule at `wiikit/`.

With ideas and code from **[The Last Story Android port](https://github.com/JS-linger/last_story_android_port)** by
JS-linger (GPLv3, itself built on this port): smoother fast movement, materials used again and joined strips
(`docs/android-port-ideas.md`).

## Building

How the release packages are made: `docs/release.md`. To build by hand:

Python 3.8+, CMake, Ninja, clang and SDL3; OpenGL 4.5 to run, or Vulkan 1.3 (`docs/vulkan.md`: needs glslang to build).

```sh
git clone --recursive https://github.com/thebradshaw/laststory-native
cd laststory-native
tools/build.sh "The Last Story.wbfs" <Dolphin>/Sys
cd build/run1 && ../recomp-build/wiiboot ../extract --symbols ../recomp/symbols.tsv --nand ../nand --fonts ../fonts
```

`<Dolphin>/Sys` is any Dolphin install's `Sys` folder: `totaldb.dsy` names the SDK's functions
and `GC/` has free boot fonts and `dsp_coef.bin`. With SDL3 in a non-standard place, set
`CMAKE_ARGS=-DCMAKE_PREFIX_PATH=/opt/sdl3`.

Keys: F5 saves a state, F8 loads it (with Shift, the one before), F11 fullscreen, F12 a GX trace; `build/keys.txt` maps the keyboard.

## Licence

GNU General Public License, version 3 (`LICENSE`), since build 46. It covers this repository's
tools, patches and documentation only, not The Last Story,
which belongs to its rights holders.

Parts from upstream stay under the MIT licence they came with, and their notices are kept:
pc-thelaststory (`licenses/pc-thelaststory-MIT.txt`: the tools and `docs/upstream`) and wiikit
(`licenses/wiikit-MIT.txt`: the submodule, which `patches/` changes).

The Xbox pad in the tutorials' films (`tools/pad_art.h`) is made from a drawing by Kat21 in
[controlleroverlays](https://github.com/datkat21/controlleroverlays) (GPL-3.0).
The DualSense in the same films (`tools/padfilm.cpp`, ICONS=playstation) is drawn from points of our own; its
proportions were taken from the photo "DualSense Wireless Controller Cobalt Blue" by Sonson2 on
[Wikimedia Commons](https://commons.wikimedia.org/wiki/File:DualSense_Wireless_Controller_Cobalt_Blue.jpg) (CC0).
Pictures smaller than the screen go through AMD's FidelityFX Super Resolution 1
(`licenses/fidelityfx-fsr-MIT.txt`), and the rule that raises the resolution again follows an idea of
[FaceShip](https://github.com/tangerineturtle1/Faceship) (GPL-3.0).

HD textures: the port reads texture packs in Dolphin's layout (`docs/60fps.md`, build 65). The launcher credits
**Matrix2525**, who made "The Last Story HD GUI+ Texture Pack", which it was written for. The pack is not in this repository.

The launcher (`setup/`) uses the fonts Cormorant SC and Jura, and the game's exit menu Cormorant SC, Questrial and Noto Sans JP (all SIL
Open Font License, texts in `setup/fonts`), and `stb_truetype.h` and `stb_vorbis.c` by Sean Barrett (public domain). Its music is an original
piece made by `setup/music/make-music.py` with instruments from Versilian Studios'
[VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) (CC0).

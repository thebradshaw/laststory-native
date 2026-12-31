# Making a release

The public packages hold no code or data of the game. They hold the port (as object files), a compiler and the
recompiler, and SETUP makes the game's program out of the player's own disc:

1. SETUP unpacks the disc image (`tools/nodtool`) into `game/`.
2. `kit/build-game.py` translates the game's program to C++, compiles it and links it with the port. SETUP shows its
   progress. The result is `bin/wiiboot[.exe]`, `bin/symbols.tsv` and `bin/built.txt`; the last says which kit made
   them, and SETUP builds again when the kit is another. A build that was stopped goes on where it was.
3. SETUP builds the graphics effects, once, and offers Play.

## The kit

`tools/kit/make-kit.sh windows|linux|macos OUT` makes it (the Mac's: docs/macos.md). What it needs is at the top of the script.

| Part | Windows | Linux |
|---|---|---|
| Compiler and linker | llvm-mingw 20240619 (clang and lld 18.1.8), only the files used | Zig 0.13's `zig clang` and `zig ld.lld` |
| Python | python.org 3.12.8 (from NuGet) | python-build-standalone 3.12.8 |
| `kit/lib` | the port as object files, the libraries it links to, one preprocessed header (`ppc.h`), `compile.txt`, `link.txt` | the same |
| `kit/wiikit`, `kit/tools` | the recompiler and the port's scripts for it | the same |

The port's build directory must be compiled with the same flags as the packages (see docs/linux.md). The profile
(`PROFILE`, optional) holds function addresses and counts only.

## The packages

`tools/kit/package.sh windows|linux|macos OUT` puts everything in one folder; it stops if it finds a file of the game's or a
finished program there. Then:

    zip -r TheLastStory-1.2-windows-x64.zip TheLastStory-1.2
    tar -czf TheLastStory-1.2-linux-x64-experimental.tar.gz TheLastStory-1.2
    zip -ry TheLastStory-1.2-macos-arm64-experimental.zip TheLastStory-1.2     (-y: SDL3.framework's links stay links)

Never add: a built `wiiboot`, `symbols.tsv`, `recomp_*`, `game/`, `nand/`, `undub/`, texture packs.

Before publishing, start SETUP from a fresh copy with a disc image and play the result: on Linux in a bare Ubuntu
22.04 root, for Windows at least under Wine.

The programs' icon is `art/icon`: in the Windows programs through `launcher.rc` and `game.rc` (with `program.manifest` and
the details Windows shows under Properties), in the Linux package as `icon.png` (its
menu entry, `add-to-menu.sh`) and `bin/icon.bmp` (the windows). `package.sh linux` needs ImageMagick's `convert` for it.

The version is written in `tools/tls.cpp`, `setup/main.cpp`, `art/icon/launcher.rc`, `art/icon/game.rc`, `tools/kit/make-kit.sh` and the READMEs in
`tools/kit/package/`.

## Virus scanners

SETUP's program is shipped as `The Last Story Launcher.exe`, never `SETUP.exe`: Windows treats files named setup or
install as installers (it asks for administrator rights for them unless a manifest says otherwise), and scanners give
such names extra weight. Both programs carry a manifest (`asInvoker`) and version details, and are stripped. The rest
of what scanners dislike stays: the programs are unsigned and new, and the launcher runs a compiler that writes a new
program. A false alarm is best reported to Microsoft as a software developer
(https://www.microsoft.com/en-us/wdsi/filesubmission), with the release's zip; signing the programs is the lasting fix.

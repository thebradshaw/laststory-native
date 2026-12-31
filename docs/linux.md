# Linux and Steam Deck

**Experimental.** It gets the same changes and the same checks as the Windows version with every build, but only in a container with software
rendering: nobody has played it on a Steam Deck or a Linux PC yet. SETUP's first page, the package's name and its README say so.

One package for both, `TheLastStory-1.0-linux-x64-experimental.tar.gz`: SETUP as a native program, which builds the game's from the player's
disc (docs/release.md).

**What it needs.** Both programs load only libc and libm by themselves; SDL3 (static) opens X11, Wayland, PipeWire, PulseAudio, udev and
the rest as it finds them. glibc 2.35 or later: built against Ubuntu 22.04's libraries, older than SteamOS 3.5's. Graphics: OpenGL 4.5.

**Building.** A folder with Ubuntu 22.04's packages unpacked (the -dev packages SDL lists, `libc6-dev`, `libstdc++-12-dev`, `liblzma-dev`)
is the sysroot; a CMake toolchain file sets `CMAKE_SYSROOT` to it, clang as compiler, and pkg-config to look only there.

    cmake -S SDL3-3.4.22 -B sdl -DCMAKE_TOOLCHAIN_FILE=linux22.cmake -DSDL_SHARED=OFF -DSDL_STATIC=ON
    cmake -S build/recomp -B build/lin-build -DCMAKE_TOOLCHAIN_FILE=linux22.cmake -DSDL3_DIR=... -DWIIKIT_EXTRA=tools/tls.cmake \
          -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc -fuse-ld=lld -pthread"
    cmake -S setup -B build/setup-lin (the same three)

`tools/` in the package: nodtool 1.4.4 (cargo, the same sysroot), 7zr (7-Zip 23.01, Alone7z), and xdelta3 3.0.11 with liblzma: the undub
patch brings only a Windows one, and its deltas need LZMA.

**Different from Windows**
- mem_large_code (mem.cpp): the program moves its own code to 2 MB pages, and asks for them for the game's memory.
  WIIKIT_LARGEPAGES=0: not.
- A crash writes the same lines to log.txt as on Windows (offsets into the program).
- Shaders are in `$XDG_CACHE_HOME` or `~/.cache`, `TheLastStoryNative/shadercache`.
- The Deck's graphics chip ("AMD Custom GPU 0405", vangogh) counts as built in: the resolution starts at the screen's own.

**Tested** in a bare Ubuntu 22.04 root (chroot, software OpenGL): SETUP, the disc unpacked from a .wbfs, the game to its title screen; the
patch tool's results compared with the Windows one's. No real Deck, graphics chip, gamescope, Wayland, pad or sound yet.

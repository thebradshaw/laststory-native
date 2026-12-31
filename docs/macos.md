# macOS (Apple silicon)

**Experimental.** Built on Linux with Zig, like the other packages, and checked there: the Mac programs compile and
link, and the renderer's OpenGL 4.1 path (below) runs the game on Linux. It has not run on a Mac yet. SETUP's first
page, the package's name and its README say so.

One package, `TheLastStory-1.2-macos-arm64-experimental.zip`, for Macs with Apple silicon (M1 or later) and macOS 11
or later. Intel Macs are not supported yet (the kit would need an x86_64 Zig and a second set of the port's objects).

**What is in it.** The same folder as on Linux (docs/release.md), with:
- `The Last Story Launcher.app`: SETUP as a Mac app. It finds the folder it is in (the app's own parent) and works
  there, as on the other systems.
- `bin/SDL3.framework`: SDL 3.2.24's own signed framework, from its release .dmg. SETUP and the game both use it
  (rpath `@executable_path/../../../bin` and `@executable_path`).
- `tools/`: nodtool 1.4.4 (cargo, for aarch64-apple-darwin, Zig as linker), 7zr (7-Zip 23.01's own `7zz` for macOS,
  renamed) and xdelta3 3.0.11 with liblzma 5.6.3 (both built with Zig). The archives' `tar` is macOS's own bsdtar.
- `kit/cc`: Zig 0.13.0 for macOS (arm64), with only the part of its library it reads for a link: `lib/std/std.zig`
  (empty: Zig finds its folder by it) and `lib/libc/darwin` (`libSystem.tbd`, `SDKSettings.json`). The game is
  compiled with `zig clang` and linked with `zig build-exe -fno-compiler-rt`, against the libc++, libc++abi and
  compiler-rt that Zig built when the port was compiled (`kit/lib`). No Xcode is needed.

**Gatekeeper.** Nothing is signed by Apple, so macOS refuses a downloaded program it hasn't seen. The README asks
the player to run `xattr -cr` on the folder once. SETUP also takes the mark (`com.apple.quarantine`) off `kit`,
`tools`, `bin` and itself whenever it starts, so that the compiler, Python and the tools it starts may run.
Everything is at least signed ad hoc, which Apple silicon requires (Zig's linker does it; 7zz and SDL come signed).

**OpenGL 4.1.** Apple's OpenGL stops at 4.1, also on Apple silicon (over Metal). The renderer is written for 4.5, so
`wiikit/runtime/gl41.cpp` puts functions of its own in place of the 4.5 ones (gl.h's pointers), made of 4.1's:
- objects made and changed by name: through a binding no one else uses (a texture unit of its own, the copy buffer
  targets, the read framebuffer), putting back what was bound
- the persistently mapped rings (vertices, indices, uniforms): memory of the program's own; video.cpp says what it
  wrote (`gl41_wrote`), and that goes to the GPU with glBufferSubData before the next draw
- vertex formats (ARB_vertex_attrib_binding): kept per vertex array and context, set with glVertexAttribPointer
- shaders: `#version 410`; the `layout(binding = N)` of samplers and blocks is taken out and set after linking (and
  kept at the end of a program's binary, for the shader cache); vertex shaders map depth from 0..1 (glClipControl)
  to OpenGL's -1..1
- GL_PRIMITIVE_RESTART_FIXED_INDEX: the restart index of each draw's index type

`WIIKIT_GL41=1` uses this path on any driver, to test it (`WIIKIT_GL41_CLIP=1` keeps the driver's own glClipControl,
to tell depth problems from the rest). The game picks it by itself when the context it gets is older than 4.5.

**Different from Linux**
- No large pages for the program's code (mem_large_code is Linux only).
- A crash writes offsets from the program's Mach-O header (`_mh_execute_header`).
- Shaders are in `~/Library/Caches/TheLastStoryNative/shadercache`.
- HDR is not offered (Windows only).

**Building** (from Linux; paths are examples):

    # a CMake toolchain: CMAKE_SYSTEM_NAME Darwin, compilers "zig cc|c++ -target aarch64-macos.11.0", Khronos'
    # GL/glcorearb.h on the include path, and an SDL3Config.cmake whose SDL3::SDL3 is -F<dmg>/... -framework SDL3
    cmake -S build/recomp -B build/mac-build -DCMAKE_TOOLCHAIN_FILE=mac.cmake -DWIIKIT_EXTRA=tools/tls.cmake \
          -DSDL3_DIR=sdl3cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE=-O1
    ninja -C build/mac-build <the port's .o files>        # (not the game's: the kit doesn't need them)
    cmake -S setup -B build/setup-mac (the same toolchain and SDL3_DIR); ninja -C build/setup-mac
    BUILD=build/mac-build TC=... ZIGLIBS=... tools/kit/make-kit.sh macos OUT
    SETUP_BIN="build/setup-mac/The Last Story Launcher.app" SDL3_FRAMEWORK=.../SDL3.framework ... tools/kit/package.sh macos OUT

`ZIGLIBS` is where Zig left the libc++.a, libc++abi.a and libcompiler_rt.a it built for aarch64-macos
(`~/.cache/zig/o/*/`). nodtool: `cargo install --target aarch64-apple-darwin nodtool --version 1.4.4` with Zig as
the linker and C compiler; Rust's standard library asks for libiconv, which Zig has no stub of: a three-symbol
`libiconv.tbd` on the library path does (macOS has the library itself).

**Tested** on Linux only: every Mac program and the kit compile and link (the kit's own steps, run with Zig for
Linux, build the whole game for the Mac from a disc), and the game runs on the OpenGL 4.1 path with Mesa. Not tried:
anything on a real Mac.

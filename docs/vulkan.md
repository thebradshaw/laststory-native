# Vulkan (after 1.2)

Chris (2026-12-31): the PC version should draw through Vulkan, for speed. The renderer (`wiikit/runtime/video.cpp`)
still speaks OpenGL 4.5; with `--vulkan` the same calls are taken by `wiikit/runtime/vkgl.cpp`, which puts them to the
card through Vulkan 1.3. One renderer, two ways to the card: every fix goes to both, and pictures can be compared.
Both files are in `patches/wiikit-local.patch`. SETUP: Picture, Graphics (`RENDERER=vulkan|opengl`, Vulkan by default).

## How

- `gfx.h`: the window and context calls, SDL's own for OpenGL or vkgl's.
- Wanted of the card: dynamic rendering, synchronization2, timeline semaphores, dual source blending, host query reset.
  Without them, or with a processor pretending to be a card (lavapipe), the game takes OpenGL and log.txt says why.
- State is recorded as set and put into the command buffer at a draw, only where it differs. What a pipeline is made for
  is 16 bytes (`PipeKey`); the rest is dynamic state.
- Shaders: the GLSL as before, rewritten a little and compiled by glslang to SPIR-V. That is the "program binary" in the
  shader cache, the same for every card.
- Pipelines: `vulkan-states.txt` in the shader cache lists the states each shader was drawn in, `vulkan-pipelines.bin` is
  the driver's. They are built in the background before they are needed. A package brings a list collected in test play
  (`shadercache/vulkan-states-known.txt`: hashes and settings only). For a state never met, `vkgl_ready` asks a thread for the
  pipeline and the draw is made with the stand-in program meanwhile (`docs/60fps.md`, build 51).
- The window: its own picture, blitted to the swapchain; present_id and present_wait keep pace where the driver has them.
- SETUP writes `vulkan-tries.txt` before a start with Vulkan and removes it when the title screen is up. After two starts in a
  row that never got there it uses OpenGL, until OpenGL has been chosen by hand once.

## Building

`-DWIIKIT_VULKAN_HEADERS=.../include -DWIIKIT_GLSLANG=PREFIX` for CMake; without them the program is built with OpenGL only.
Vulkan-Headers 1.3.296 are only headers. glslang 15.1.0, static, for each system:

    cmake -G Ninja -S glslang -B glsl -DCMAKE_TOOLCHAIN_FILE=... -DCMAKE_BUILD_TYPE=Release -DENABLE_OPT=OFF -DENABLE_HLSL=OFF \
          -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_TESTS=OFF -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX=PREFIX

For Windows add `-DCMAKE_CXX_FLAGS=-femulated-tls` (GCC's libstdc++ there keeps thread storage so).

## Trying it out

`WIIKIT_VK_CPU=1` allows lavapipe, `WIIKIT_VK_DEVICE=` part of a card's name, `WIIKIT_VK_NOWAIT=1` no present_wait,
`WIIKIT_GLDEBUG=1` the validation layer (lines "vk: ..."). `WIIKIT_PERF=1` adds a line "Vulkan, all of this second".

## What was checked, and what not

Here, on lavapipe with validation on and silent: the town, the first dungeon, the status page, the title, a new game's
opening, tutorial films, loading and saving, 60 and 120, upscaling, resizing, the exit menu, save states. 126 pictures (real
and in-between frames) against OpenGL's: at most 0.002% of a picture's points differ by more than 8 of 255.
Not checked: HDR; cards other than the one below.

## On the ROG Ally (Chris, 1.3 test 1)

"Easily the best modification to the game so far." AMD driver 26.9.2, half an hour of play. The log:

- The renderer took 14 ms of a game frame's 33 in the busy places with one in-between frame; a pass about 4.6 ms.
- 120 was asked for, but 60 shown nearly all the time: the three in-between frames came to 27 to 29 ms, the limit was 27, and every
  try ended after a second. The limit is 31 now, one late frame no longer ends it, and a try waits until it should fit.
- The resolution went from 1080p to its least in the first minute, while one thread built the pipelines (some 250 ms each with this
  driver) and the stand-in, a heavy program, drew. It came back only when the chip was done within 5 ms of the last command; 5 to
  7 was usual. Up to 10 counts now where the chip's own time leaves room (for 120: for all three in-between frames).
- Two to four threads build pipelines now, those waited for first.

Test 2 on the Ally: 120 held for long stretches (the renderer 15 to 28 ms of 33), 60 in heavy places (1,500 draws a pass and more).
Chris found test 1, steady at 60, more fluid in some way. The log: 13 falls from 120 to 60 in 200 seconds of play, and the screen's
refresh learnt while the game loaded, as 100.5 Hz, so frames went by the clock and not with the screen. Test 3:
- Back to 120 only after 4 seconds with clear room, and later each time it did not hold (up to 30 s). On that log's numbers: 6 changes.
- A refresh that does not fit what the screen says is learnt again after 10 s, then later; the quicker third of the flips counts.
  Locked to the screen, flips a little late add up and the game gets the retrace it is owed, so it keeps its speed.
- Handing work to the card stops the renderer 1 to 4 ms a game frame at 120, 13 at worst. A thread of its own can do it
  (WIIKIT_VK_SUBMITTER=1), but 5 of 62 starts crashed inside Mesa's software driver with it and none of 62 without: off.
- "Shimmering in the edges where it's blurred", in first person: the game's depth of field picks the blurred or the sharp picture a
  pixel at a time by the depth, so a thing near the camera was soft inside and cut hard at its outline, and the cut crept as the view
  turned. Its blur now reaches three of the game's pixels past the outline, fading (gxshader.cpp, `blur_past`; WIIKIT_SOFTBLUR=0: as
  before). Seen here in the town's aiming view, not on the ship.
The list of states from this play (475) is in the package's.

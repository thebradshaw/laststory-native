# 60 frames a second

Status: experimental (`TLS_FPS=60`). The default is the disc's 30.

## What the engine does

The engine steps by frames, 30 a second, and flips on every other retrace
(`atnGfx` `+0xCC`, set at each update by 80479D8C from the settings' rate, read by
`atnGfx_PreRetrace` and `atnGfx_PostRetrace`).

Its settings (`Config`, the object at `-0x6618(r13)`) hold a rate at `+0x30`, 30 on the disc.
Only gravity reads it: 51 places, each by its square (`mullw r0,r0,r0`).

## First try: the settings' rate (wrong)

Setting the rate to 60 makes the frames flip at every retrace, and nothing else follows:
on a GPU the game ran at twice its speed, with sound distortion on the title's confirm
(reported from the first Windows test build, 2026-11-11).

## Second try: the engine's slow motion

The engine has one global speed: `+0x3A4` of the object at `-0x6718(r13)`, 1.0, less in slow
motion. 119 places read it through that pointer and 47 store it, in 32 functions; gravity's 51
sites read it too, and so do the effects (`atnEff_Advance`).

With `TLS_FPS=60`:

- `tools/tls.cpp` clears `+0xCC` before the retrace callbacks read it: a flip at every retrace.
- `tools/speed60.py` patches the recompiled C++: the 107 reads of the speed outside the
  functions that store it, and the getter at 802F0988, multiply it by `g_tls_speed` (0.5).
  The world moves in half steps, twice as often.

What does not follow the speed will run twice as fast. Candidates, to be checked on a GPU:
menus and 2D animations, cutscenes (the event system has its own frame counters), timers,
the camera.

## Tested

Linux, software rendering, so no real frame rates: at 60 the game runs from boot into
Chapter 1's first tutorial without errors. Speeds are unverified until a run on a GPU.

## Attempt 3: frame interpolation (current)

The first two attempts changed the game's own stepping and drifted its
timing (animation and event timing, reported on hardware). The third leaves
the game at its own 30 fps and works in the renderer (`--interpolate`, in
`patches/wiikit-local.patch`): each frame's command record is kept, and once
the next frame is complete it is replayed a second time as the halfway
frame. Each draw is matched to the frame before by what it draws (primitive,
vertex format and count, bound textures, position matrix index; then the
same without the count), and gets its position, texture, normal and
projection matrices halfway between the two; vertices moved on the CPU
(skinning, sprites) are lerped too. Matrices that change too much (a cut)
and vertex jumps (a particle born again) are drawn as they are. The halfway
frame has its own EFB and EFB copies and restores the renderer state after,
so the real frame is untouched. It is shown one retrace before the real
frame: 17 ms more latency. Headless check in Chapter 1: 99% of draws matched,
the halfway frame equidistant from its neighbours. Debugging:
`WIIKIT_INTERPDUMP=DIR,FIRST,COUNT,STRIDE`, `WIIKIT_INTERPDEBUG=FRAME`.
The slow motion experiment is still there as `TLS_SLOWMO60=1`.

### Build 8: effect flicker

A camera-turn test with a halfway frame every frame showed torch fire, its
glow on the cave wall and its reflection in water dimmer in roughly one
halfway frame in six. Two causes, both fixed in `video.cpp`:

- Additive draws (blend on, destination factor ONE: fire, sparks) matched
  only by kind were often a different particle of the same effect. Their
  vertices are no longer lerped; they draw as in the real frame.
  Flickering frames in the test: 32 of 180 before, 0 of 120 after.
- A halfway frame read an EFB copy it had not made itself from the real
  frame's latest one, which may be a frame ahead. The first real copy over
  an address in a frame now keeps the old one aside (`start_copies`) for
  the halfway frame to read.

Also for lower-spec PCs: textures of 256x256 and up decode across threads
(`gxtex_decode_parallel`), and a halfway frame is left out while a whole
game frame already waits (so the game never slows to wait for them).
`WIIKIT_INTERP_ALWAYS=1` turns that off for tests; `WIIKIT_INTERPDEBUG=A,B`
logs each halfway draw's match, blend and textures for frames A to B.

### Build 16: one camera move for still scenery

The camera's move between frames (`cam_delta`, the median over unmoved
scenery) is made rigid and halved exactly (`cam_half`: quaternion half
angle, translation solving (I + Rh) th = t). Matched draws that sit where
the camera alone would take them are drawn with `cam_half` instead of their
own element-wise lerp, so all still scenery moves as one. The pairing check
predicted the frame before's position with `cam_delta` instead of its
inverse (`cam_inv`); fixed (refusals in the cave test: 60k to 25k). Cuts:
a turn over 50 degrees a frame (was about 14).

Native 60 (the game stepping at 60) was tried twice before interpolation
(see above) and drifted animation and event timing; doing it properly
means finding every system that counts frames (events, camera, menus,
timers), a larger job kept as an option.

## Attempt 4: native 60 with frame counters found (build 17)

`TLS_SLOWMO60=1` (the engine's speed halved, a flip every retrace) plus the
game's own frame counters. `tools/counters60.py` finds every place in
main.dol that loads a field, steps it by 1 or 2 and stores it back (3,460;
3,292 reach the recompiled code) and routes the step through
`tls_count(site, step, old)` (tools/tls.cpp):

- `TLS_COUNTSURVEY=FILE`: per site, hits, frames hit, first and last frame,
  frames where the old value was 0, the largest old value (written every
  600 frames).
- `TLS_COUNTERS60=FILE` (site numbers): those step only on even frames.

Timers are the sites hit about once per object per frame whose value keeps
growing (not a tally reset to 0 each frame), in game code below 0x80500000
(the libraries above: halving NW4R's sound counter at 805B5D68 halted the
game in DVDReadAsync). The opening chapter gives 14: `config/counters60.txt`.

`TLS_COUNTERS=FIRST,N,EVERY[,FILE]` scans MEM1/MEM2 for words stepping
steadily over N frames; `tls_counters_done` is a breakpoint for
`build/gdb/watch.py`-style watchpoint tracing of their writers.
Floats mostly follow the speed already (95 of 96 round-step float counters
stepped 0.5 at 60).

### Build 18: half-speed characters

Measured with TLS_OBJLOG (the player task's position, +0x600/+0x608): walking at native 60
covered about 22 units/s against about 43 at 30. Bisecting the 108 patched speed reads with
TLS_SPEED_FULL found two, 8013CC80 and 80143920: both multiply the speed by the character's own
time scale (+0x400, 1.0) into the step that moves it, and what they scale is already halved
upstream, so halving them too moved characters at a quarter per update. They now keep the full
speed by default (walking measured ~45-50 units/s). The cinematic timeline (Event::Manager),
movie players (Event::MovieTask, atn::VideoTHP), 2D UI animations (atn::D2A_Task) and the
title sequence (NewTitleTask) count frames, so they update every other frame at 60
(TLS_NATIVE30=0 turns that off).

### Build 19: exact movement, movies drawn every frame

Build 18's full-speed reads overshot to double speed (TLS_OBJLOG: ~87 units/s against ~43 at
30). 8013CB68 (character movement, ~75 callers) gets in f2 a step its callers already scaled by
the speed and multiplies it by speed x the character's time scale again (8013CC98
`fmuls f29, f29, f30`): the step goes as the speed squared. speed60.py now multiplies that one
product by 1/speed (tls_unspeed), keeping f30 halved for everything else: walking 44.3 units/s
(p50) against 41.7 at 30. TLS_UNSPEED=0 turns it off.

atn::VideoTHP's update both steps the movie and draws it, so skipping it hid the movie on
alternate frames (the tutorial and flashback flicker). Only THPPlayer_DecodeNext (805B6124: decodes
the next frame, steps +0x180) now waits every other frame. Matched against a 30 run frame by
frame, the movie timeline runs 1:1 with game time and the movie shows on every frame.
Event::MovieTask runs every frame again.

Headless tools added: WIIKIT_PAD_FPS=N (the pad script's seconds are game frames / N, so runs
repeat), WIIKIT_DUMP_FRAMES=A-B (dump only those game frames; files named
frame_PRESENT_FRAME.png), TLS_TASKLOG=1.

## Attempt 5: named matrices (build 20)

Back to the game at 30 with a renderer-built in-between frame, but paired by the engine's
identity instead of guessed from draws. tls.cpp hooks GXLoadPosMtxImm (80618350): before each
load it writes an XF load of one word to 0x1100 (no such register) carrying a name: hash of the
caller (LR), the matrix's address, the caller's r31, and how many loads with those three came
before in the frame. In a gameplay frame ~1022 loads from 11 callers, 399 distinct (caller,
address) pairs, the same sequence every frame. gx.cpp turns the marker into VC_XFTAG before the
next position-matrix load; video.cpp keeps each name's matrix for this frame and the one before,
writes the halfway matrix (quaternion slerp of the rotation, lerp of scale and translation; none
where it jumped) into XF while replaying the frame as the halfway one, and skips the draw
matching for draws whose position matrices are all named. Headless (opening chapter): 92% of
halfway draws placed by name. TLS_MTXTAG=0 turns the names off (old matching), 1 drops r31 from
the name; TLS_MTXLOG=file:FIRST:N logs the loads.

## Build 21: pairing named copies when their count changes

Build 20 paired the k-th load of a tag with the k-th load in the other frame. When streaming
changed how many copies of a piece were drawn (camera turning), copies were mispaired and jumped
halfway across the screen: the wall gaps and flicker Chris saw. Now the same occurrence index is
used only when both frames loaded the tag equally often; otherwise each matrix takes the nearest
unused one. Distance is min(camera-compensated, raw) translation (some named matrices are not in
camera space), limit 0.08*|t| + 2. Unpaired matrices in perspective view space move with half the
camera change. Headless camera-turn test (padturn.txt, 30 triples around frame 3236): outlier
pixels mean 243 -> 211, max 1350 -> 494.

## Build 22: characters

Two causes of the character flicker Chris saw in build 21 (limbs and their shadows):
- Weighted skin vertices are drawn with matrices blended on the CPU from several bones. Those are
  not rotations (columns not orthogonal), and mtx_halfway's quaternion read them wrong: elbows and
  shoulders bent into poses neither frame had. Sheared matrices (column dot > 0.02) are now lerped,
  which is exact for a blend of bones.
- Unique names (one load in both frames) were still held to the "too far" limit; a limb swinging
  4-8 units at distance 20 was refused and left at the real frame's pose. Unique names now always
  pair (mtx_halfway still refuses a jump).
- The frame before's ghost draws, replayed inside the halfway frame, went through the named-matrix
  pairing and used up this frame's pairs (1.67M refused pairings -> 32k).

## Build 23: shadows and close-ups

- Projected textures (dual-texture texgen from the position through a named matrix, then a post
  matrix at 0x500+) carry the real frame's camera in the post matrix. In the halfway frame the
  position is in the halfway camera's view, so the texture slid by half the camera's move
  (Chris: shadows jumping). The post matrix is now P * cam_half^-1 for those texgens.
- Uniquely named matrices skip mtx_halfway's jump check: close to the camera (cutscenes) a
  character's view-space move per frame exceeds half its distance and was refused.
- Headless camera-turn test: outlier pixels mean 192 -> 157.
- Debug: WIIKIT_XFLOG=frame logs every XF load of that frame.

## Build 24: frame pacing

Chris's build 23 log (RX 6650 XT, x2): renderer 7 ms a frame (in-between 3 ms), yet 3792 of
30506 halfway frames dropped "too many ready" and the window showed 52-58 fps in many seconds.
present() ran only when the emulated retrace counter changed; when the loop (exec + swap) missed a
retrace, two retraces gave one present, the queue went past 3 and a halfway frame was thrown away:
30 fps moments among 60, read as shaking. With interpolation the queue is now shown on its own
clock (one frame per 16.6 ms, SDL_DelayPrecise between; at once when 3 wait), and the drop limit
is 4.

## Build 25: neck seams; shared-scratch models

- mtx_halfway now uses the polar decomposition M = R S for every named matrix: R slerped, S
  (scale and the lean of CPU-blended skin matrices) lerped. Build 22 lerped blended matrices but
  slerped rigid ones; at a seam (head rigid, neck blended) the two disagree slightly: the neck
  flicker Chris saw in close-ups.
- Model_DrawShapeMtx (8009B9E8) is hooked; its r4 (the model) goes into the names of its loads
  (8009BA28/8009BA5C/8009BB30), which all come from one scratch matrix. Instances of one model are
  still one name (their draw-list entry, r23 in the caller, is not stable across frames); they pair
  by nearest.
- Texgen debug: WIIKIT_TGLOG=frame. Position texgens through named rows with a post matrix are the
  shadow/light projections build 23 corrects; normal-sourced texgens (env maps) are left as is.

## Build 26: shadows from the real frame; texture matrices named

- Orthographic 3D passes (xf[0x1026] != 0) in a halfway frame use the real frame's position
  matrices (xf_real, a copy of each XF load before halfway is applied). They are the shadow casters
  drawn from the light; the ground reads the shadow image through the real frame's light
  projection, so casters at halfway poses put the shadow off by half a frame's move (Chris: shadows
  flickering while characters move).
- GXLoadTexMtxImm (80618420) is hooked: 3x4 texture matrices loaded to matrix memory get names
  too (low bits 11, position names are 01). The renderer halfways them like position matrices but
  keeps their rows out of row_named (the draw and projected-texture tests stay about positions),
  gives them no camera move when unpaired, always applies the jump check, and refuses a
  translation change over 0.3 (a scroll that wrapped). Normal-sourced texgens (reflections on the
  cave rock and the wet floor by the save point) turned with the real frame's camera, so their
  texture moved in steps of 30 a second over a surface moving at 60 (Chris: textures that seem to
  update at a slower rate when the camera turns).
- Headless, at the cave save point: about 1050 named texture matrices a frame pair; about 20 a
  frame (many instances sharing one name, mostly particles) are refused and stay real.
- Debug: WIIKIT_FARLOG=frame logs each pairing's two matrices and whether halfway accepted them.

## Build 27: quarter-way frames; menu waits

- Chris's build 26 video (arena, camera spins), measured frame to frame on the upper scene's pan:
  steady stretches step 48 px a 60th, others alternate 24/72, i.e. in-between frames a quarter
  of the way along. Cause: a draw not wholly named (matched to the frame before, or moved with the
  camera) was lerped from the current XF, whose named matrices VC_XF had already made halfway:
  halfway of halfway. Those paths now start from xf_real (mid_matrices(a, real=true)). The save
  point scene uses none of them (camera estimate fails there: too few unnamed draws), which is why
  headless tests there never showed it.
- Equip menu: opening it composes ~66 equipment textures (atnTex_Composite), each with a
  GXDrawDone wait; headless 96% of the time is that wait. g_dd_pending (gx.cpp) counts draw-done
  points sent and not reached; while one is pending the render loop neither stops at a retrace nor
  presents (up to 50 ms), so the game is not held behind frame pacing. log.txt gets "perf: N
  equipment textures composed in X ms (Y ms waiting for the renderer)" once a burst.
- TLS_HITCH also times draw-done, copy back, unswizzle and compression per composite.

## Build 28: a presenter thread on the screen's refresh

Chris's build 27 log (RX 6650 XT): renderer 0.6 ms a frame, yet 57.9 frames shown a second and
1033 renderer steps of 15-24 ms with nothing uploaded or linked; his video, measured per frame,
had runs of even 24 px steps broken by a frame shown twice and the next skipped. The renderer
showed frames on a 16.6 ms timer of its own (60.24 Hz) against a 59.94 Hz game and a screen of
its own rate, on the same thread that renders, and the driver held it a refresh at a time.

- With interpolation (and without WIIKIT_OLD_PRESENT=1) a second GL context, shared, on its own
  thread, owns the window: it takes one frame a refresh from pres_q (slot, texture, a fence the
  renderer set after the copy), blits it and swaps with vsync, then glFinish so it wakes at the
  flip. The renderer's context moves to a hidden 1x1 window (with both contexts on the window's
  drawable Mesa deadlocked after 3 frames).
- The refresh is learnt from the flips (median of 120 after the first 30): within 3% of the VI
  field period (59.94 Hz), the presenter calls hw_vi_retrace at each flip and os.cpp's clock
  stops making its own (g_vi_external): the game's clock is the screen's, nothing drifts. Faster
  screens hold each frame for the refreshes a 60th covers; flips that do not wait (vsync refused
  or forced off) fall back to a 59.94 Hz clock.
- log.txt: the reported mode rate, the measured refresh, and with fewer than 58.5 shown a second,
  refreshes with no new frame, frames dropped and late refreshes (over 25 ms).

## Build 29: the camera's move from named matrices; a frame in hand

Chris's build 28 log: the lock engaged (flips 16.65 ms, 60.06 Hz), Equip composites 104 ms (4 ms
waiting), yet 1-5 refreshes a second with no new frame and ~460 renderer steps of 15-24 ms. Its
totals: 0 draws moved with the camera, 0 matched: nearly every draw is named, so estimate_camera
(which used only unnamed draws) seldom knew the camera. Named copies sharing one name (floor
pieces drawn through one scratch matrix) were then paired by raw distance, refused on a fast turn
and left at the real frame's place: in his arena video the floor zigzagged (+11/-4 px alternate
frames) under an evenly panning scene.
- estimate_camera: with fewer than 64 unnamed samples, also the position names loaded once in both
  frames (A * B^-1, median per element). Headless at the save point: camera known in 1157 of 1441
  halfway frames (before: ~none).
- Presenter: after a refresh found the queue empty (past the first 600 frames), it keeps one frame
  in hand from then on (one 60th more latency, no repeats from a late renderer).

## Build 30: projected textures from each row's own matrices

Chris's build 29 log: 75 repeated refreshes in ~455 s (pacing fine). His arena video, per frame:
upper scene even, floor pattern +12/-22 px alternating (build 28: +11/-4), so the halfway frame's
floor texture sat ~17 px off. Build 29 made cam_ok true in most frames, which switched on the
build 23 post-matrix correction P * cam_half^-1 far more often: its error grew.
- Now, for a position texgen through a named row with a post matrix, P * Mreal * Mhalf^-1
  (Mreal from xf_real, Mhalf the halfway row): every vertex gets the real frame's texture
  coordinates, no camera estimate. WIIKIT_PROJFIX_OLD=1 (settings PROJFIX=old) keeps the old one.

## Build 31: post matrices named; texture coordinates halfway between both frames

Chris's build 30 video, measured frame by frame: the scenery pans evenly, the stone floor's
shapes too, but the floor's rippling light (a bright dappled pattern over the stones) moves
-12/+6 px in alternate frames: it scrolls by itself every game frame, and the halfway frame
showed the real frame's scroll (P is the real frame's post matrix), so its whole step landed
in the in-between frame. Build 30's P * Mreal * Mhalf^-1 pins a texture to the surface: right
only for a texture that does not move over it.
- tls.cpp names post matrices too (GXLoadTexMtxImm ids 64-125, tag low bits 11). The halfway
  frame pairs each with the frame before's (post_prev) and remembers each named position row's
  pair (row_prev).
- Projected textures: C = (Pprev * Mprev + Preal * Mreal) / 2, Q = C * Mhalf^-1: every vertex's
  texture coordinates are halfway between the two frames' own (exact for a surface-fixed
  texture and for one sliding over it). A named post matrix on a texgen whose row is not a
  named position: the post matrix halfway (mtx_halfway).
- A scrolling texture matrix that wrapped round (offset jumping by a whole texture) was left at
  the real frame's; now the frame before's is moved by the same whole number and halfwayed.
- log.txt's last video line counts post matrices named / moving and the draws that used both
  frames. WIIKIT_PROJFIX_OLD=1 (settings PROJFIX=old) still gives build 29's way.

## Build 32: shadows from the real frame again; build 31's slowdown; F9 snapshot

Chris's build 31 log and video (arena): renderer ~30 ms per frame pair (build 30: ~10), shadows
jumping, the floor moving only every other shown frame while pillars and walls move evenly.
- Texture coordinates that sample an EFB copy (shadow maps, drawn from the real frame's casters)
  keep the real frame's coordinates (TEV order and indirect stages give the texcoord -> map).
- The two-frame formula only when the row's previous matrix is known too.
- Halfway post matrices: skipped when unchanged (the identity, most draws), cached per post slot;
  post pairing by load order only (no nearest search per load). Build 31 changed the XF UBO on
  nearly every draw.
- F9 (or WIIKIT_SNAP=frame): six frames of prev/mid/real pictures to snap/ and the first halfway
  frame's texgen log (row / post named and paired, maps, EFB copies) in log.txt.

## Build 33: F9 snapshot delayed for a camera spin

Chris's build 32 F9 snapshots (arena) were taken with the camera still: prev, halfway and real
within 0.2 levels of each other, so nothing to see. F9 now starts 60 frames after the key and
records 12; the texgen log also gives each draw's position row (named, paired, moved in the
halfway frame), vertex count and first vertex.

## Build 34: F9 variants

Chris's build 33 spin snapshot (arena): walls/pillars at ratio 0.50 in the halfway frames, the
floor's left part ~0.9-1.2 (near the real frame's place); every perspective draw's position row
was named, paired and moved. So a texture layer of the floor stays at the real frame's place.
F9 now re-draws each of the first six halfway frames five times with one fix off (g_dbg_var:
1 texgen fixes off, 2 texture matrices not halfway, 3 shadow-map coordinates blended, 4 post
matrices real, 5 = 1+2), saved as c_v1..c_v5, to find the layer.

## Build 36: Home opens the port's pause box

Build 35's WPADProbe name fixed the first crash; Chris's log then crashed in HBMRsoCalc on another
unnamed WPAD call (80661300). Chris: drop the Wii menu altogether. video.cpp now strips Home from
every channel (Remote and Classic bits) and, on a press, shows the Esc box (Resume / Quit);
the game never sees Home, so HBM is never opened. WIIKIT_NO_DIALOGS=1 logs instead (headless).

## Build 37: the game's own camera

Chris still saw the arena floor choppy while turning and suggested rethinking it from scratch.
The camera object lives at a fixed address (pointer at -0x6708(r13), 8087EFB8; its view matrix
at +0x3AC, eye at +0x354, found by dumping memory on two frames of a turning camera and looking
for the rigid matrix V that makes V^-1 M constant for most loads: 1022 of 1120 moved loads).
tls.cpp sends V ahead of each frame's first GXLoadPosMtxImm and whenever it changes (an XF load
of 12 words to 0x1101, VC_VIEW in the renderer). In the halfway frame the k-th view of this
frame pairs with the frame before's k-th; the in-between camera is the camera's world matrix
halfwayed (slerp turn, eye on the straight line). A named position matrix goes to
Vhalf * W, with W = V^-1 M: the same W in both frames (scenery) is used as is, a moving object's
W is halfwayed. Unpaired named matrices: Vhalf * Vcur^-1 * M. WIIKIT_NOVIEW=1 / TLS_NOVIEW=1 /
CAMERA=old go back to build 36. Cave test (frames 836-851, turning): mean |ratio - 0.5| per
patch 0.070 -> 0.059, share within 0.1 of halfway 87% -> 91%; no visible faults.
Debug: TLS_VIEWSCAN=F1,F2 dumps both frames' memory and loads; /home/user/tools/viewscan.py.

## Build 38: the flash guard

Chris (build 37): floor fixed; light shafts / a lamp's glow flicker on camera turns, plus rare black
and white flashes. His save (lamp room) reproduced it here: every few in-between frames the shaft
region came out 5-8 levels brighter (or darker) than both real frames. Not ghosts, not pairing
(build 38 also pairs same-named matrices by world place, view_repaired), not depth copies:
taking the in-between frame's colour copies from the real frame removes it, but the full-size
copy is the in-between picture itself, so that is no fix. Root cause still open (random per
run; snapshot variants 7-14 and WIIKIT_SNAPVARS=list in video.cpp for the next look).
Shipped instead: each in-between frame is shrunk to 64x56 with the real frames either side
(GPU blit + mipmap, read back); if 6% or more cells lie more than 6 levels outside the two real
frames' range the in-between frame is not shown. In the lamp room 64 of 1615 (4%) were held back.
FLASHGUARD=0 / WIIKIT_FLASHGUARD=0 turns it off.

## Build 39: the flash check without waiting

Chris (build 38): lighting much better, but much slower. His log: renderer ~28 ms per frame even
on a 26-draw screen, game 20-30 fps: build 38's glGetTextureImage of the three shrunk pictures
waited for the GPU (and, with vsync on the presenter, for its flip). Now the renderer shrinks
them into a PBO behind a fence (8 slots, lum_start) and the presenter decides when that halfway
frame comes up (lum_verdict: only if the fence has signalled, else shown unchecked). Lamp room
headless: 69 of 1959 halfway frames held back, no GL errors.

## Build 40: where the renderer's time goes

Chris (build 39): tavern still heavy. His log: game at 30, renderer 28-32 ms per game frame
(in-between 10-14). gdb sampling here was useless (llvmpipe waits; GALLIUM_NOOP crashes).
WIIKIT_PERF now adds "perf: renderer steps" (ProfScope timers: draw(), apply_state, GL draw
calls, VC_XF, efb_copy, VC_TEXUP, estimate_camera; real | in-between). Tavern here (llvmpipe):
the port's own work is small (state 0.2, rest of draw 2-4.5, matrices 1-3.5, camera 0.8 ms);
the GL calls are everything, so on Chris's AMD (Windows OpenGL) the driver's per-call cost is
the suspect: next is cutting GL calls per draw and the copies' cost, guided by his numbers.

## Build 41: binds only when they change

Chris's build 40 tavern log: GL draw calls only 1-3 ms a frame; the rest of draw() 6-7 ms (real)
and 10-14 ms (in-between), VC_XF 0.7-1.7 | 2.2-5.3 ms. bind_textures called glBindTextureUnit and
glBindSampler for every used map of every draw; now bind_unit caches per unit (efb_copy's binds
go through it too). Headless tavern: textures bound 0.2 ms a frame, no GL errors, picture fine.
The perf line now splits draw() into state / matrices to the GPU / textures bound / vertices /
GL draw calls / matching and the rest, and counts draws.

## Build 42: no waits on the GPU at the rings

Chris (build 41): better but the shown rate swings (30-52 a second); the cave too since about build
38. His log: ~2,070 draws per frame, renderer 32 of 33 ms; real-frame "matrices to the GPU" 3.5-5.6
ms (in-between 1.1): ubo_put's fence wait when the 32 MB ring came round (7 MB a frame, twice).
UBO ring 32 -> 128 MB, VBO ring 64 -> 192 MB. Build 38's world-pairing search over all of a name's
loads only for names of at most 16 (n^2). Flash check timed ("flash check" in the perf line). A
straight 64x56 blit for the check (no mipmaps) was tried and dropped: it held back 16% of halfway
frames headless (texture detail as flashes) against 4% with the mipmaps.

## Build 43: flash check off by default

Chris (build 42, FLASHGUARD=0): "the game works much better". His log: shown below 58.5 in only
8 of 78 seconds; real-frame matrices to the GPU now 0.8 ms (the ring fix worked). Still heavy:
~2,350 draws a frame, renderer 30 ms per game frame, in-between VC_XF 5.6 ms and the rest of draw()
3.7 ms. Package only: FLASHGUARD=0 default (1 turns the check on). The light-shaft flicker's root
cause (the in-between frame's own colour copies) is still open.

## Build 44: lighter in-between frames

Chris's build 42 tavern log put the in-between frame's VC_XF matrix work (~5.6 ms) and the
rest of its draw() (~3.7 ms) as the largest remaining costs.

- video.cpp: the four per-name maps (tags_prev, tags_cur, tags_used, tags_occ) are one map of
  `TagRec {prev, cur, used, occ, gen}`. A real load is one lookup, an in-between load one
  lookup; `used`/`occ` reset lazily when `mid_gen` moves on (no per-frame clear); at frame end
  each record swaps prev/cur and records with nothing left are erased.
- The world pairing (same_w) tests the translation first and keeps W1 (this load seen from the
  in-between camera) and the matched W0; the by-view path reuses them, and a world-paired
  match goes straight to the static case.
- gx.cpp: VC_DRAW's header gains a u64 of the position-matrix rows its vertices use
  (7 << row each; all ones if a row reaches past 63), gathered right after decode_vertices.
  The in-between frame's "all rows named" test is one AND instead of a scan of every vertex
  (132-byte vertices: ~60 MB read per in-between frame in the tavern).
- Local tavern save (llvmpipe, scenes differ run to run, so per 1000 in-between draws):
  matrices 4.33 -> 3.35 ms, rest of draw() 3.76 -> 2.82 ms; real frame unchanged.

## Build 45: the flash repair

Chris (build 44): the picture is better with the flash guard on, the speed better with it off;
asked whether the flashing pieces could be drawn from one camera. Tried in the lamp room
(Chris's 5th save, frames 740-979, blocks 160x112 of the 1280x896 dumps more than 6 levels outside
both real frames; baseline 14 of 240):
- the in-between scene copy read at in-between coordinates (WIIKIT_SCENETC=1): 12, no clear change;
- 3D draws read the real frame's full-size colour copy (WIIKIT_SHAFTREAL, default on): 8;
- 3D draws read all real colour copies (WIIKIT_SHAFTALL=1): worse (25, a lasting dark patch).
Shipped: flash_fix(), a GPU pass on each in-between frame before it is shown: the three pictures
shrunk to 64x56 (256x224 + 2 mip levels, linear), each pixel of the in-between frame scaled by
clamp(m, min(p,r)-tol, max(p,r)+tol)/m of its region (tol 4 levels, WIIKIT_FLASHFIX_TOL; factor
0.6-1.6). No read-back, nothing held back. Lamp room: 2 of 240 (both just over 6). Timed under
"flash check". WIIKIT_FLASHFIX=0 / FLASHFIX=0 off.

## Build 46: ghosts by the game's camera, queues of light sheets, build 45's repair off

Chris's clip of build 45 (2026-12-22): at 6.9 s one frame has a second lantern and dresser beside the
real ones; near 8.5 s lamp glass and wall turn greenish. The earlier flash counts used coarse blocks
with no allowance for movement: allowing one block, 12 of the 14 "strong flashes" stay with the
repair on, so it mostly fought movement, and dimming clipped highlights made the tint. WIIKIT_FLASHFIX
is now off unless 1. WIIKIT_SHAFTREAL / SHAFTALL are gone: one EFB copy address is written several
times a frame, so "the real frame's copy" is only the last of them.
- Ghosts (the frame before's draws whose kind this frame lacks) were placed by estimate_camera. Now by
  Vhalf * Vprev^-1 for the view the replay is in, and skipped when the draw's named matrix is loaded
  as often this frame (another mesh or batch of the same thing). The replay also left the frame
  before's xf_real, row_prev, post_prev and row_named behind for the draws after it: put back.
- Same-named loads that change places (11 light sheets round a save point: the oldest goes, the rest
  move up, a new one joins; they turn to the camera, so the exact test missed them): matched by
  position alone (within 0.002 + 1e-4 * size); in a name once seen to do that (TagRec::queue), a load
  that stands nowhere the frame before had one is new and is not paired.
- Measured by drawing the same in-between frame both ways in one run (WIIKIT_GHOSTCMP=1 with
  WIIKIT_INTERPDUMP saves c_g0 new, c_g3 old pairing; runs differ, so comparing two runs says little).
  Areas of 16x16 outside both real frames' range, +-2 areas of movement allowed. Lamp room: the old
  ghosts changed 24 of 115 frames; the new pairing 131 -> 22 areas in 50 frames, no frame worse.
  The clip's own room was not reproduced here. WIIKIT_PAIRLOG=first,last logs the pairings.
- Tried and dropped: correcting the view by a step the scenery shares (there is none).
- Loading a save on Chris's PC: 12-24 fps for ~6 s, renderer idle, few MB read. PROFILE=1 in the
  package (WIIKIT_PROFILE=1, Windows only) samples the game's thread; resolve with the same exe.

## Build 47: copies of a room piece, native outfit compression

Chris's clip of build 46 (2026-12-22, the bedroom with the lantern): frames 108, 399, 567 and 1051 each
hold a grey wall and a dresser standing in the room, one in-between frame each; in 567 the real wall by
the lantern is missing. Pieces of a level made from one model share one name (the shape is in it, the
copy is not). Turning, one copy is culled in the frame another comes in: one load each, paired by name
without a look at the distance, drawn halfway between the two places.
- Reproduced in the save room next to it with a full camera turn (WIIKIT_WORLDLOG=FILE writes each named
  load's place in the world and its pair's, 28 words each): 5FED7AED 133 units, A757BD91 44, EAC711D1
  11, E67B9EF5 3.5, all quite still before and after.
- Rule: still for two frames and now over 0.6 units (or turned) away: another thing, not paired, drawn
  at its real place from the in-between camera. A moving thing: only past 3 units + 4 times its last
  step. People first in view also land far from their last pose; the loads after a leap go with it, so
  a figure stays whole. Far figures are posed every other frame, hence two frames.
  WIIKIT_LEAPLOG=1 logs them; WIIKIT_GHOSTCMP=1 saves c_g0 new, c_g4 old.
- atnTex_CompressCopy (outfit textures to CMPR) is native: same bytes in 111 of 111 textures
  (TLS_DXTCHECK=1 runs both; TLS_DXTOLD=1 the game's own).
- Loading: Chris's two slow logs (12-24 fps) each composed 30 outfit textures in 710-982 ms, the smooth
  one none. Compression was only 1-2 ms each here, so it does not explain it. The burst line in log.txt now
  gives each part (draw-done, GPU copy back, rows, compression, rest).
- Seen live (WIIKIT_LEAPLOG): the rule catches all four. Pictures of 30 other frames, old and new, are the
  same to the byte, and so are those of the leaps there: the pieces were out of sight. The bedroom itself
  was not reached headless (walking from the save point towards the two doors works: left stick, after
  the camera turn; the door was not reached yet). WIIKIT_DUMPLEAP=1 dumps only frames with a leap.

## Build 48: outfits read back in one trip, programs made ready early, zooms halfway

Chris's build 47 log (2026-12-22):
- Loading a save, 12-27 fps for ~7 s: 111 outfit textures composed in 3634 ms, 3450 of it copying back
  from the GPU. An outfit is three atnTex_Composite objects queued together (800D8FEC: at +0x318, +0x368,
  +0x10; done flag at +4); only the last goes through the CPU, reading back its own copy and the second's
  (the alpha mask) for each mip level, every one its own wait for the GPU: ~94 ms an outfit.
  Now gx_copy_batch marks the copies made while composing, and the first read brings them all back into
  one buffer after one fence. TLS_READBACK1=1: one by one. WIIKIT_READCHECK=1 compares the two.
- A conversation opening: steps of 598, 281, 233 and 228 ms within two seconds, nearly all in "state",
  i.e. glUseProgram: the driver finishing programs at first use, linked or from the cache. The link
  thread now draws an empty triangle with each program: the cache's in the background from the start, new
  ones before they are handed over, all together once no other is being linked (0.7 s at most).
  WIIKIT_NOWARM=1: not. log.txt says when the driver still holds the renderer over 10 ms and for what.
- Aiming in steps: the game's camera zooms 65 to 45 degrees in five equal steps (ZL) and 45 to 27 in four
  (ZR), leaving in two, and the in-between frames kept the real frame's angle of view, so the zoom ran at
  30 while the camera's place moved at 60. Projections are now paired between the frames like the views
  (prjs_cur) and the half-angles' tangents go halfway (WIIKIT_NOZOOM=1: not).
- tools/tls.cpp set_camera eases it: atnGfx_SetCamera (80116BD4) copies the camera the play modes worked
  out (eye +8, target +0x14, angle +0x50, matrices from 8004B378) into the graphics object. While a
  trigger was pressed or let go within 45 frames and the angle steps, the step goes into an offset that dies away as a critically
  damped spring (0.6 a frame, ~10 frames in all); the game's own fields are put back after.
  AIM=original in the package (TLS_AIM_RAW=1): as the game has it.
- Pad scripts can hold the triggers: "[z" / "]z" ZL, "Z" ZR, "l", "r". WIIKIT_CAMLOG=1 logs each real frame's
  camera. A run without --interpolate at --scale 1 reaches the save in under a minute.

## Build 49: baked light paired by what it is, effects built outside the game

Chris's build 48 log and video (2026-12-22), walking about Lazulis City:
- The hiccups: all 37 stalls came while the driver was linking a new program. The link thread and its shared
  context do not help: on this driver (AMD) a link on any thread blocks the renderer's glUseProgram.
  A process of its own does not share that lock. wiiboot now starts itself again as `--link-shaders`
  (3 helpers at 8 cores or more, 2 at 4, else 1; below normal priority): a program's sources go in by a
  pipe, its binary comes back, and the game's link thread only loads it. No helper, or one that fails:
  linked in the game, as before. The shipped sources without a binary for this driver go to the helpers
  at start, too. WIIKIT_LINK_HELPERS=N (0: none). log.txt: "new effects built outside the game".
- The blue awning by the door, part black for single frames (video 28 to 32 s). Every surface with baked
  light loads its place on the shared light sheet (a scale and an offset, 1/14 and 10/14, say) as a post
  matrix, all by one name, in the order drawn. The halfway frame paired them by number: one piece culled in
  the frame another came in, and all between were lit from halfway to a neighbour's place (the awning:
  0.0742, 0.7033 for 0.0714, 0.7143). Now one that the frame before had too stands still (a hash set per
  name, no search); the rest pair by order among themselves, and a mere scale and offset only if it
  moved in the frame before as well, keeps its scale and goes a small step (a scrolling texture does).
  WIIKIT_GHOSTCMP=0,5 saves c_g0 new, c_g5 as build 48.
- Finding it: cutscenes run on the wall clock, so a slowed CLOCK_MONOTONIC (LD_PRELOAD) gives the shot
  enough frames headless. Pad token "*0" / "*1" / "*2" (no in-between frames / on / also debugging pictures);
  WIIKIT_PADFILE=file is read again as it grows. WIIKIT_AREALOG=x0,y0,x1,y1 logs the draws that start in
  that part of the screen; WIIKIT_AREADUMP=file saves all each was drawn with (matrices, uniforms,
  textures, vertices), real and halfway: comparing the two named the wrong matrix at once.
- Checked here: on the rooftop shot (the same in-between frames, both ways) build 48's way goes dark on the
  awning in about one of four or five, the new way in none; in the cave, 74 in-between frames of a camera turn are the same
  to the pixel. The arena's scrolling floor light was not replayed. With an empty cache every new program came
  from the helpers; with both killed in play the game went on, linking in its own process. Not run on
  Windows here (no working Wine), nor timed on the AMD driver.
- 145 more shader sources ship with the package (tavern, city intro, Central Plaza): 335.

## Build 50: a read past the end of a name's matrices

Chris's build 49 log (2026-12-22): no stall behind the driver any more (build 48: 37), 19 of 198 seconds under
58.5 shown; then "host access violation at 0000021bb3b5d00c", in a scene that looks round in first person.
- Since build 44, the test for "stands at the same place in the world" (same_w, translation first) stepped the
  matrix pointer by the row twice: for row 1 its last word is 12 bytes past the matrix, for row 2, 28. On the
  last matrix of a list that ends with a memory page it is a crash (page start + 0x0C, as in the log), and
  everywhere else the test compared the wrong numbers and nearly always said no. Nothing to do with the view.
- Found by an AddressSanitizer build of the runtime alone (clang -fsanitize=address,bounds with
  -D_GLIBCXX_ASSERTIONS, linked to the ordinary librecomp.a; needs libclang-rt-18-dev): it stops there
  within a minute of a run with --interpolate. Worth running before each build.
- A crash now logs the code address as an offset into the exe and the calls that led there: look them up
  with nm on the exe that shipped.
- Checked: that build plays from the city save through both aiming steps, a cutscene and the Central Plaza
  with nothing found; 213 in-between frames (cave, city, camera turning) are the same to the pixel before and
  after. Chris's own scene was not reached here.

## Build 51: people no longer come into view piece by piece

Chris's build 50 video: a cutscene in the town opens on an empty street, Zael and Dagran without heads; some
people appear after 2.5 s, the rest after 5. The log of that moment: 54 programs new to that PC, 24.4 s of
linking shared by three helpers. A draw whose program was not ready was left out (since build 11).

- The stand-in: one program that does what any generated one does, reading the XF and BP registers at run
  time (after Dolphin's ubershaders; `gx_uber_gen` in gxshader.cpp, its registers in uniform block 3). A draw
  whose own program is still being linked is made with it. It is linked before play, once per driver, and kept
  in the shader cache. `WIIKIT_STANDIN=0`: left out as before; `2`: everything drawn with it.
- Programs asked for in play are linked one at a time (`WIIKIT_LINK_PLAY`): with three helpers at once the
  renderer's own work took twice as long and the game ran at 5 to 19 frames a second until they were through.
- `WIIKIT_LINK_DELAY=MS` makes the helpers as slow as AMD's driver, to see such a scene here.
- Checked: 166 in-between frames (title, cave, city, tavern) drawn both ways, the same but for a stray pixel off by
  no more than two levels. The city save with an empty cache and 5 s a program: before, an empty sky for the
  whole run; now complete from the first frame. The AddressSanitizer build walked the city with programs
  arriving late and found nothing. The cutscene itself was not reached here (its first person search was), and
  nothing was timed on the AMD driver.

## Build 52: the same pictures for less work

Chris asked for a review of what was built so far for speed. Measured without a graphics card's part in it:
`WIIKIT_NORASTER=1` draws nothing, `=2` leaves out the GL draw calls too, so what remains is the port's own
work; perf on the renderer thread in the Central Plaza (about 2,000 to 2,400 draws a frame).

- Everything was compiled with -O1. The runtime and tls.cpp now with -O2 (tools/tls.cmake). The recompiled game
  code stays at -O1: -O2 made no difference to the game thread there.
- A draw's vertices were copied three times by the renderer: into the frame's record, into the vertex ring for
  the real frame and again for the in-between one. The record now holds on to the game thread's own buffers
  (`Seg`), and the in-between frame draws the vertices the real one put in the ring (`DrawRec::vbo_seq`, at most
  two quarters back). Only a draw whose vertices go halfway themselves brings its own.
- Half of draw()'s own time went into walking the pieces' headers to add up their vertices, each step a wait for
  memory. gx.cpp now puts the sum in VC_DRAW's header.
- The in-between frame takes each draw's key from the real frame's record, and a draw by names uses XF as it
  stands; no copy of its matrices is made only to be compared.
- log.txt's step timers (`ProfScope`) read the system's clock twice each, a tenth of the renderer's time: now
  the CPU's counter, one matrix load in 16, and nothing without WIIKIT_PERF.
- WIIKIT_GHOSTCMP=0,7 saves c_g0 new, c_g7 with nothing taken over from the real frame's draws.
- Measured there, scenes of equal size (2,200 to 2,600 draws): the renderer's work for a game frame and its in-between
  frame went from 69.6 to about 41 ms on the test machine (flash check on in both, as the package leaves it off).
- Checked: 379 in-between frames (title, cave, city, tavern) drawn both ways, the same to the pixel; the
  AddressSanitizer build in the city save, nothing found; the tavern without --interpolate. Not run on Windows or
  timed on Chris's PC.

The lanterns' flicker (Chris, build 51): their glow takes a new value every game frame, 30 a second, and repeats
after about 19. The title screen's lantern does the same in the recording of the original (frame to frame
correlation 0.70, here 0.67; swing 4.1, here 4.7), so it is not too fast. The town's lanterns were not compared
with a recording.

## Build 53: the bloom setting

BLOOM=100 (as the game has it) to 0 (none): the engine's own bloom pass, by its own switch and strength. See
docs/dolphin-codes.md.

## Build 54: 2D animations at another size

The interface's pieces are .d2a animations, each played by an atn::D2A_Task. tls.cpp notes which one a task plays
(D2ATask_Init) and, while it draws (D2ATask_Draw), can place its elements anew: D2ACommon_Placement gives each
element's position and size on the game's 640 x 448 screen, parents taken in. One line in `d2a_scales` per
animation: its name, the scale, and the point it shrinks towards.
- COPYRIGHT=60 (percent; 100 as on the disc, 0 hidden): the title's copyright line, title_logo_nm.d2a.
- log.txt names an animation as it comes on screen ("d2a: ... on screen", once per half minute it was away);
  TLS_D2ALOG=1 logs every one made and where every element lands. BATTLE START was not found by name: none of the
  files is called so, and the first fight of the tutorial does not show it.

## Build 55: the undub patch, and the BATTLE START label

- UNDUB=1 (WIIKIT_OVERLAY=undub): a file under undub/files replaces the disc's file of the same name. disc.cpp gives
  each a place past the disc's last file and changes the FST the game sees, so it may be of any size. The
  extracted game is untouched. Nothing of the patch is in this repository.
- 3-undub-setup.bat (in the test package) builds that folder from the player's own copy of "The Last Story UNDUB
  patch v1.2": its voices copied, its xdelta patches applied to copies of 18 movies, pack/filesystem.pk/.pkh and
  preload/boot.pk/.pkh with the patch's own xdelta3.exe, which checks the result. Run under Wine: the same
  bytes as the patch applied by hand. 2-play.bat asks for undub/ready.txt, written last.
- Checked in the first scene by comparing the game's sound with the voice files: the Japanese lines play with it
  on, the English ones with it off. A patched movie plays. The patch also brings back the Japanese names
  (Dagran is Quark, Syrenne is Seiren).
- disc.cpp keeps at most 64 files open. It kept every file open before, and a Windows program may have 512:
  a long session with many voice lines would have run out, and new files would have read as zeros.
- BATTLESTART=70 (TLS_BATTLESTART, percent): BATTLE START is the action prompt's label (ID_ICON_SUB_BATTLE), as
  large as SAVE or OPEN on the disc. Text_Draw (80067480) draws every such string; tls.cpp shrinks it and BATTLE
  RESUME about the middle. Checked at a save point with SAVE renamed to each of them.

## Build 56: the crossbow's buttons

- CROSSBOW=R (default): while the aiming mark (ui_seek.d2a) is drawn, R and ZR press the game's A (shoot) and A its ZR
  (look closer). A button keeps the job it was pressed for until it is let go, so letting go of ZL with A held does
  not press A in the world. CROSSBOW=A (TLS_CROSSBOW_A=1): as the game has it. In tls.cpp, crossbow_buttons.
- Checked at the cave's save point against the game's own controls: the same shot on R as on A before, the closer view
  on A. The SHOOT prompt still shows A: that belongs to the button pictures, not done yet.
- WIIKIT_PAD: "[a" holds A, "]a" lets it go.

## Build 57: the Xbox pad's buttons

ICONS=xbox (default; TLS_ICONS=a or b, after CONFIRM), ICONS=original. tools/icons.cpp, tools/padfilm.cpp.

- **Pictures.** The button prompts are cells of ui_font_con (white letters, the ring is another picture), the marks in
  texts and tutorials cells of icon_tutorial_c. wiikit's gx asks a filter of the port (gx_set_tex_filter in rt.h) for
  each texture as it is uploaded; the two sheets are known by their bytes' hash and drawn again four times as large, the
  letters from strokes of our own. The renderer makes their smaller levels and filters them with a sampler of its own.
- **Which button.** The game has a table of its marks ($TBa, $MBczl ...) at 8073CE90, 52 bytes each: the text (UTF-16, 20
  bytes), the picture, its cell with the Remote (+0x18) and with the Classic (+0x1C). It pairs A with a, B with R (b in
  menus), C with L, Z with ZL, 1 with -, 2 with +, + with y, - with x. So the texts show the Classic's by themselves, but
  for the $M marks, whose two cells are the same.
- **Texts.** Message_Find (801F3E20) looks a text up by its number; it is put right in place first (icons_text). The first
  tutorials (8000000-8000999) give the Remote's button, an empty line, then the Classic's: cut at the line, the $M
  marks turned into the Classic's. The table's texts have CR LF. 8006201 (aiming) swaps shoot and zoom with CROSSBOW=R.
  In English it says RT, as the prompt; elsewhere RB (both shoot), as a text may not grow.
- **SHOOT.** An XF load to 0x1110 (no such register) says which picture a sheet with more than one takes: while
  aiming, ZR where the A is. The interface's draws only queue their pictures, so it is set for as long as the aiming lasts.
- **Films.** movie/tt001 to tt008 have the Wii Remote and the Nunchuk painted in. After THPPlayer_DecodeNext the decoded
  planes (player at 807C9AA0: +0x14C, frame number +0x158, frames +0x50, size +0x80) get a panel with a pad over them.
  When they show and what is lit was read off every frame (the colours that leave the sepia); films are known by their
  number of frames. tt009 has none.
- Not changed: the options' controller page (ui_controller1_*: a Classic Controller), 1 and 2 on icon_tutorial_c.
- Checked here: the first tutorial from a new game, four from the menu's list (three with films, lit as painted), the SAVE and SHOOT
  prompts, the options' controller page (its list agrees with the texts), CONFIRM=B, X skips, Y opens the menu, LB resets
  the options. Headless and under Wine, not on a real pad. The films' pad was laid over all nine offline.

## Build 58: the films' pad drawn from a real one

Chris: base the pad on free Xbox controller art, and match the tutorial's style. tools/padfilm.cpp.

- **Shape.** Kat21's xbox_one_black.svg (github.com/datkat21/controlleroverlays, GPL-3.0, as this repository is).
  tools/pad-art.py takes the outlines of the shell and bumpers into tools/pad_art.h and rounds the grips' ends; the logo is
  left out. The rest (sticks, D-pad, buttons, triggers) is drawn at the drawing's places. The triggers sit lower than in it.
- **Style.** That of the films' own Remote, read off them: cream (Y 229, U 99, V 148), pen lines, a soft shadow, presses as
  blurred color in the films' own colors. Except A: green, as the pad's (the films' blue would read as X).
- **No box.** Build 57 hid the painted Remote and Nunchuk with a panel. The pad now covers nearly the same area; what
  shows beside it (cord, stick ring, the Remote's edges: `painted()`) is filled from the nearest film on four sides.
- Cost: about 0.2 ms a film frame, 0.12 s once at the start (on this slow CPU).

## Build 59: SETUP

The launcher, in setup/ (see its README). On the game's side only two things in wiikit's video.cpp: WIIKIT_WINDOW_AT
puts the window where the launcher's is, WIIKIT_READY_FILE is made when the first pale picture shows.
Its settings are 2-play.bat's; compared under Wine with a stand-in game that lists its arguments and environment:
the same for the default settings, with everything changed, and for FPS=native.

## Builds 60 and 61: music in SETUP

An original piece for the title music's background (harp, held strings, deep bass; C minor, 140): the solo violin arrives
with the title screen. Chris heard three: strings and no tune ("too much string section"), a piano tune over it ("too much
piano"), and the background alone, harp in front. Both programs recorded through a hand-over: the title music begins
5.6 s before the picture here, so SETUP fades out and waits a second in silence before it starts the game.

## Build 65: HD textures and 120 fps

**HD textures** (`HDTEX=1`, `WIIKIT_HDTEX=folder`; wiikit's hdtex.cpp). A pack in Dolphin's custom texture layout:
`tex1_WxH[_m]_HASH_FORMAT.dds`, HASH the XXH64 of the texture's largest level as it lies in memory. Written for Matrix2525's
"The Last Story HD GUI+" (442 pictures, DXT3, four times the size). The pack is not in this repository: its pictures are
reworked from the game's and it states no terms of use.

- Only textures of a size and format the pack has are hashed, when they are uploaded. The record then carries VC_TEXHD, and the
  renderer binds the pack's picture in the game texture's place once it is on the graphics card (the game's own until then).
- One thread reads the whole pack from the start, what the game has asked for first, and makes the smaller levels (the pack has
  none): colors weighed by alpha, encoded as DXT3 again. 557 MB with them; 6.5 s here. The renderer uploads about 4 MB per piece
  of record. DXT1 and DXT5 files work with the levels they have. (Build 66 reads more, below.)
- The port's Xbox button sheets (icons.cpp) win over the pack's; with ICONS=original the pack's show.
- `WIIKIT_HDTEX_LOG=1` lists what matches: 57 from the title into the city save.

**120 fps** (`FPS=120`, `--hfr`). Three in-between frames instead of one, at a quarter, half and three quarters (`mid_t`; every
place that took a halfway now takes `between()`; the camera's part by halving its move twice). What a name did in earlier
frames is brought up to date by the first of the three only (`mid_again`). The presenter takes a turn every 120th of a second; on a 120 Hz
screen every second refresh is one of the game's retraces.

- Needs a screen of 115 Hz or more, else one in-between frame as with FPS=60. The same for a while (30 frames, doubling to 900)
  when the renderer's work would not fit in 27 ms, a frame waits, or the graphics card is two frames behind; log.txt says why.
- Measured in the cave with the camera turning: 0.23, 0.52 and 0.77 of the way by phase correlation in 17 places. With the GL
  calls left out (`WIIKIT_NORASTER=2 WIIKIT_SCREEN_HZ=120`) about 117 to 120 shown a second, the game at 30, and the way down
  to one frame and back when this slow CPU falls behind. Not seen on a real 120 Hz screen.

## Build 66: the player's own texture packs

SETUP's Texture pack page takes a folder (or an archive that Windows' tar can unpack) and writes its place to
`texture-pack.txt`; `HDTEX=own` passes that as `WIIKIT_HDTEX_OWN`. The own pack comes first, the included one fills in the rest.

- Asked for by Chris with a UHD pack in mind (lunarEcho21's: 6.9 GB packed, about 10.7 GB unpacked by its page). So hdtex.cpp
  loads a pack from end to end only where it fits in 80% of its budget (3 GB at most). Else a picture is read when the game
  first uploads its texture; those not drawn for the longest go when the budget is spent, and come back when drawn again.
- The budget is 55% of the graphics memory the card reports free (768 MB to 8 GB; 2 GB where it does not say;
  `WIIKIT_HDTEX_MB` sets it). `hdtextures-seen.txt` in the shader cache lists what was used, to be loaded first the next time.
- Read as well now: BC7, plain 32-bit DDS, smaller levels in `_mipN` files, names with a palette's hash or `$` for it. The
  palette hash follows Dolphin's scheme from memory: no pack with such names was here to check it.
- Tested with a made-up pack of 1.2 GB (BC7, plain colors, a folder name with an umlaut) and a budget of 60 MB: shown in
  place, removed and loaded again, Matrix2525's in the gaps. The real UHD packs were not tried.

## Build 69: a plain window

- The title bar says only the game's name (`WIIKIT_TITLE`). `SHOWFPS=1` (`WIIKIT_TITLE_FPS=1`) or F10 puts the frame rate back.
- wiiboot.exe is a windowed program on Windows, so no console opens with it, however it is started. What it says goes to stderr
  as before, which SETUP and 2-play.bat send to log.txt. The package's batch files moved to its `without-setup` folder.

## Build 70: SETUP fetches the UHD texture pack

Texture pack, Get the UHD pack: the player's browser opens the pack's forum page, and SETUP waits for the file to arrive in the
Downloads folder, unpacks it to `texture-packs/NAME` and sets `HDTEX=own`. The pack itself is neither hosted nor included.
Tested with made-up packs (.7z under Wine and Linux, a 1.2 GB .zip on Linux only). The forum page and the real pack were not.

## Build 71: the graphics chip as the slow part (ROG Ally)

Chris's log from a ROG Ally (Radeon graphics in the processor, a 120 Hz variable-refresh screen, FPS=60): the game at its 30 and the
renderer's own work at 5 to 17 ms of 33, yet 28 to 57 frames shown and 10 to 30 dropped a second. Two causes:

- The presenter learnt the screen's rate from its first 120 flips (15.04 ms, 66.5 Hz) and counted by it from then on. Such a
  screen flips at the pace it is fed, and each flip also waited for all of the chip's work (`glFinish`). Now a learnt rate that is
  not what the screen says it has is not used: the presenter sleeps until a frame's time, by the clock, and does not wait for the
  chip. The same on every screen of 90 Hz or more that isn't locked to. 60 Hz screens go on as before. For `FPS=120` such a screen
  was taken for too slow (one in-between frame); it is believed now.
- The resolution was three times the Wii's (1,584 lines) for a screen of 1,080. `SCALE=0` now goes by quarters between about 0.6 of the
  screen's lines and what it was before (`S`, `S_least`, `S_most`; explicit scales stay fixed). Built-in graphics start at the screen's own lines.

`GpuLoad` reads two timestamps per game frame, some frames later, so nothing waits: how long the chip took, and how long after the
last command it was done. Six of twelve frames late: a quarter or half a step down. Five calm seconds, and a time that would still
fit: a quarter up; where that was too soon, twice as long until the next. The buffers keep their largest size; only the part in use
changes, between two game frames.

- The frame's start state is no longer copied whole twice: the copy to the XFB clears 448 of 528 lines, so those are cleared again
  (checked against the old copies: 0 of 10 million pixels differ, color and depth).
- With `FPS=120` the resolution gives way before the in-between frames do.
- When the retraces come from the screen's flips and none has come for 0.1 s, the clock gives them.
- Testing: `WIIKIT_FLIP_MS=15` (a flip takes this long), `WIIKIT_FAKE_GPU=45` (ms a frame takes at the largest scale; from frame
  `WIIKIT_FAKE_FROM`), `WIIKIT_SCALE=1.25`, `WIIKIT_STARTCOPY=1` (the start state copied whole).
- Not measured on the Ally. The black picture Chris saw there with FPS=120 was not reproduced.
- **The black screen at the start** (three frames, then nothing; seen since build 59, and on Chris's ROG Ally with
  FPS=120, first try only). The game's blocking disc reads (8059DC50, 8059DD4C) call DVDReadAsync and only then clear
  the flag its callback sets. A read that is done by then has its answer wiped, and the wait never ends. No Wii disc is
  that quick; a cached file is, when the thread is held up for a moment. The callback's answer is now kept and given
  again (disc_turn, tools/tls.cpp). TLS_DISC_FAST=2 brings the hang about every time, =1 the same with the repair.
- **A slow game at 120.** Chris's second log: the screen learnt as 119.75 Hz and the game's clock tied to it, then 13 to
  27 game frames a second with the game thread and the renderer idle: the flips came late (x3 is too much for that chip)
  and the retraces with them. After two seconds with more than 15% of the flips missing the game goes by the clock
  again; a screen below 90 Hz is learnt anew after 10 s (then 20, 40, ... 300). Test: WIIKIT_FLIP_LATER=MS,FROM,TO.

## Build 72: weaker devices, with nothing to set

Chris (2026-12-25): the player should not have to find out which resolution is too much. FaceShip
(github.com/tangerineturtle1/Faceship, GPL-3.0) was read for it; its PLAN.md has measurements from an ROG Ally X.

- **Taken over (the idea; crates/render/src/fit.rs).** A Radeon lowers its clock when it has little to do, so a frame's
  time says nothing of the room left. Where frames are done early all the while, one step up is tried after 15 s and kept
  if it holds; if not, that one step is taken back and the wait doubles.
- **Upscaling.** The presenter draws a picture smaller than the window through AMD's FSR 1 (fsr1.h, MIT): EASU, then RCAS
  at 0.7. Only where it is wider in the window and not more than a tenth less high; a frame held for another refresh is
  only sharpened again. WIIKIT_FSR=0: the plain stretch. An upscaler over time (FSR 3) wants motion vectors: not here yet.
- **Remembered.** shadercache/resolution.txt: the chip, the window's height, 60 or 120, and the resolution held for 20 s.
- **Looked at and not taken.** Busy waiting: the whole game took about half a core at the title, nothing to win.
  Redrawing only for copies (exact.rs): the port draws no such frame. Pictures between recorded once (KeptScene) and the
  pairing on a thread of its own: the first needs Vulkan's command buffers; the second is open.

## Build 73: the game's own thread

Chris's Ally log (build 71 or 72, 2026-12-26): resolution at its least, the graphics chip done in 10 to 23 ms, the game at 22 to 28
of its 30 steps in busy scenes while it waits for nothing: the game thread is over its 33 ms. perf (tavern, city) showed
over half of that thread in the runtime, not the game:

- **Checksums** (hash_mem, 8 bytes at a time, one after another): a third of the thread in the tavern. 20 MB a frame, of it 13 MB
  only to see whether the game had written over a screen copy. hash_seen does 64 bytes at a time (XXH3's scheme, SSE2);
  copies look at one line in eight (hash_lines). hash_mem stays where a hash names a picture (icons, films).
  Against the full check: 0 of 140,000 looks answered differently.
- **Vertices** (decode_vertices): an attribute at a time, its format settled before the loop; the formats worked out only when
  their registers change. WIIKIT_VTXCHECK=1 compares with the old reader: 31 million draws, 0 different.
- **psq_l/psq_st** of plain floats in place instead of two calls each (ppc.h; 40 million against the old way, 0 different).
- The pipe's bursts and words copied whole, the trace switch and the timers cheap.

City, same place, CPU a game frame of the game thread: 47.1 -> 32.1 ms (19 -> 28 game frames a second, no rasterizing).
Tavern: 13.5 -> 8.4 ms.
Tried without gain: __restrict on the context, -O2 and x86-64-v3 for the recompiled code (as many instructions).

## Build 74: display lists kept on the graphics card

Measured first: the city draws 158,000 vertices a frame in 1,100 display lists of nothing but draws, 97 of 100 the same as in the
frame before (the tavern 23,000 in 200, 98 of 100): the engine poses its people by matrices, not by writing vertices.
Every one was read, written as 132 bytes into the record (20 MB a frame), and copied to the card. FaceShip keeps such geometry.

- **gx.cpp, call_dl**: a list seen in a second frame becomes a KeptMesh (video.h): its VC_DRAWs, and the same as triangles
  with every different vertex once. At each call its bytes and the stretches of the arrays it reaches are summed; the same:
  one VC_KEPT with its address goes into the record. Changed: read as before, kept again after 16 frames, longer each time.
- **video.cpp**: vertices and triangles go behind the ring and behind the quads' indices in the same two buffers; one
  glDrawElementsBaseVertex a part. No room: drawn from its pieces, through the ring. VC_KEPTEND gives one up, freed 12 frames on.
- A list's draws begin and end with it, kept or not, so the in-between frame pairs them as before; a pair out of one kept list
  needs no comparing.
- WIIKIT_KEPT=0 switches it off; WIIKIT_KEPTCHECK=1 reads every kept list again and compares: 220,000 lists, 0 different.

CPU a game frame, game thread and renderer (build 72, 73, 74): city 47.1/21.1, 32.1/19.7, 25.0/14.8 ms; tavern 13.5/6.3, 8.4/6.4,
6.6/5.0 ms.

## Build 75: a ghost pass inside a kept list

Chris on build 74: "ran a lot better", but stray shapes and a crash (read at +5e9ee, in draw). In the in-between frame, draw() runs
the ghost pass before the first draw laid over the scenery. That replays part of the frame before through exec_bytes, whose
kept lists replaced kept_mesh of the draw it interrupted: the rest of that list was taken out of another mesh's memory.
ghost_pass now keeps and restores kept_mesh, kept_part and draw_rows, and the loop over a list's parts holds its own pointer.
(draw_rows was already lost this way before build 74: such a draw could be paired by the wrong rows.)

- Reproduced with the memory checker in the cave save (camera turning): build 74 stops at the same place in draw.
- WIIKIT_KEPTCHECK=1 also counts ghost passes inside a kept list. The tests of build 74 had none, or too few: they must be > 0.

## Build 76: loads, triggers, edges

Chris on build 75: no crash, no orange line; hitches where areas and screens come in (ROG Ally), stress in the tavern.

- **Long steps named** (gx.cpp, step_end): a game step over 45 ms is logged with what it was at; WIIKIT_STEPSTAMP=1 adds when, on
  perf's `-k CLOCK_MONOTONIC`. The town's load had six; four were the game's own library loops: memset, strlen, strchr, LZ77, a bit
  map search in the small-block allocator, each byte by byte.
- **tools/natives.cpp**: those by the host, with memcpy, a table of runs, PSMTXConcat and PSMTXMultVec. TLS_NATIVECHECK=1 runs both
  and compares (millions of calls in two saves, 0 different); TLS_NATIVES=0 the game's own.
- **Textures by helpers** (gxtex_job): the first frame of the town brings 156. Bytes copied at the bind, decoded by up to four threads,
  waited for by the renderer. 51 ms of that step became 7, the step 129 to 85 ms. WIIKIT_TEXJOBS=0: as before.
- **Looking at textures again**: a compressed one by one line in eight each time (TexEntry), whole for 60 looks after a change.
- Smaller: the pipe's stores by a shorter way, calls through tables remember where they were found, programs found by the key's words
  without making a string, names' records remembered (tag_find), one draw in 8 timed.
- CPU a game frame in the city, side by side with build 75: game thread 24.7 to 22.8 ms, renderer 14.8 to 13.2.
- **Triggers** (trigger_buttons): ZR also presses R. ZL has jobs of its own (aim; Turn on the Equip screen): in the menus (camp_*.d2a
  drawn) a tap is L, held it is ZL; in the field it is left alone. TLS_TRIGGERS=own: as the game has it.
- **Edges** (edges.h): an FXAA-like pass on the finished picture, before FSR 1, only where the picture is smaller than the window.
  WIIKIT_EDGES=0 off.
- SCALE takes quarters (1.75: the 900p step). Both sticks pressed in: F9's pictures at once, all three in-between ones at 120.
- Testing: the pad script's *3 draws nothing, to walk somewhere quickly; WIIKIT_PADFILE writes its time to FILE.now; TLS_TEXTLOG=1
  logs each text the game draws. (Outfits are drawn at the load: with *3 on then, they stay black.)
- Open: Chris sees an NPC's dress flicker at 120 in the soldiers' parade. Not reproduced: 60 and 120 checked in the plaza and streets.

## Build 77: the frame rate from the screen

Chris asked for SETUP to detect the refresh rate. FPS=auto, the first choice: SETUP reads the current mode of the display its window is
on (screen_rate) and starts the game with --hfr from 115 Hz up, else --interpolate. The row shows what it came to; the help names the
rate, and says so when the display lists 115 Hz or more at this size but is set lower. 2-play.bat passes --hfr, which looks for itself.
SETUP_SCREEN_HZ=now,most pretends. No rate reported: 60.

## Build 78: light on bodies, and a compiler that has seen play

**The flicker on clothes and hair** (Chris: a dress in the soldiers' parade, then Lisa's hair, snap 6). A band across the hair had its
shine from elsewhere, in in-between frames only, at 60 as at 120. Variants 1 and 5 of the snapshot (no projected coordinates' fix)
and 6 were clean. That fix places texture coordinates made from positions (light patterns, shadows) by one matrix for a draw, taken from the
row of its first vertex. A body's draw has several bones, some without a pair, and vertices the game posed itself under a row without a
name. Now, for draws of several rows or whose row has no pair, by the camera: P V for each frame, halfway between, times the in-between
camera's inverse; the same matrix for every piece of a body. On EFB copies (shadows): a row with a name is looked for, else so too.
WIIKIT_POSTROW=0: as before. Variant 20 (WIIKIT_SNAPVARS=20,0) draws the old way beside the new on the same frame: in the town save, camera
turning, a fortune teller's hood went dark in the in-between frame, and does not now. Scenery is as it was.

**Profile-guided build.** Everything compiled once with -fprofile-generate, played in three saves (town, tavern, cave; a scratch source
writes the profile after 100 s, one file per process: `%p`), then compiled at -O2 with -fprofile-use. The profile is not in the repo
(18,414 function addresses with counts; no code and no names of the game's). Game thread a frame, side by side: town 19.3 to 17.6 ms, tavern 7.2 to 6.3. Linux: docs/linux.md.

## Build 79: reflections, the first load, button shapes

**Reflections in polished floors** (Chris: the castle's move at a lower frame rate, at 120). The hall's floor samples a 320 x 224 EFB copy: the
hall drawn from under the floor by a mirrored camera. The in-between frame draws that picture anew, with halfway matrices, but the floor
read it where the real frame's floor does: coordinates that sample an EFB copy kept the real frame's place (right for shadow maps, drawn from
the light with the real frame's casters). Now a copy of a part of the EFB that was drawn with a camera's projection counts as a mirror
(`mirror_copies`) for draws whose texture matrix is that camera's bare projection, and its coordinates follow the floor's halfway place: P' = P Mhalf Mreal^-1. WIIKIT_MIRRORS=0 or variant 21: as before.
Checked in Chris's castle save, camera moving, against the two real frames carried half the floor's movement: average difference 27 before,
7 after, where the two ways differ. The city's water (a 160 x 112 copy) had the same
fault. The marble's and metal's shine (sphere maps) went halfway already in every draw looked at.

**The first load** (Chris, ROG Ally: lag and crunchy sound, most after an install). Three causes. The game's disc reads ran in its own
thread under the devices' lock: a slow file open (cold cache, virus scanner) stopped game and sound; now a thread of their own does them
(`disc_later`, ios.cpp; WIIKIT_DISC_SYNC=1: as before), and the large files are opened once in the background at the start. About 350 GPU programs
were built while the save loaded; SETUP now has `wiiboot --prepare-shaders CACHE PART PARTS` do it while it is open, and waits for it, at
most 2 minutes, before the first start. The sound had 50 ms ready: it now starts with 120, sinks to 50 while all is calm and goes up to 160
after a shortage, with a short fade where it does run out (WIIKIT_AUDIO_MS fixes it). WIIKIT_DISC_SLOW=OPEN_MS,MS_PER_MB pretends a slow disk:
with 700 ms an open, 3 breaks in the sound before, none after.

**Shoulder buttons' shapes.** Tutorials and texts: drawn into icon_tutorial_c (icons.cpp, `shoulder`). Prompts are animations of three pictures:
ring, disc, letters; `prompt_shapes` (tls.cpp) looks through what an animation queued and, where the letters are a shoulder button's, gives
ring and disc that button's line and body from the letters' sheet's two empty cells. TLS_ICONTEST=1 shows RT in place of A everywhere.

## Version 1.0: SETUP builds the game

The public packages hold no game code: SETUP translates and compiles the game's program from the player's disc, with a compiler that comes
along. How: docs/release.md. The result is the program of build 79 (same translated files, same machine code). The recompiler keeps what
its first look through the program found (`_kept`, discover.py), so translating takes a third less time.

## After 1.0: spoken battle hints once per battle

HINTS=once (TLS_HINTS=once; default repeat, as on the disc), in tls.cpp, `say`. TLS_SAYLOG=1 lists every line as it
starts.
- An area's script asks for a line by number (its command at 803A5804), and InfoMessage_Play shows the subtitle and
  starts the voice. In the first dungeon's bridge battle it asks for line 5032 (Dagran, the archers on the bridge) every
  210 frames, 7 seconds, until the archers are down.
- A repeat still runs, for as long as its voice would take, but with no voice and an empty subtitle: scripts wait for a
  line's end and set flags at it, so they go on as before.
- The game's manager has the battle's switch at +0x5638 (0: a battle is on; 80374964 sets it). Outside a battle nothing
  is held back (someone spoken to twice answers twice), and what was said is forgotten when a battle ends or an area's
  lines are loaded.
- Left alone: the characters' battle cries (their own code starts them, 803E3BE8), lines without a voice, and a line
  that was cut short the first time.

## PlayStation buttons

ICONS=playstation (TLS_ICONS=p, or q with CONFIRM=B: the circle confirms). The same sheets, texts and films as build 57.

- **Pictures.** icons.cpp's xbox() gives, for each Classic button, the PlayStation pad's mark at the same place: c, o, s, t
  (cross, circle, square, triangle: strokes of our own), L1/R1 in the bumper shapes, L2/R2 in the trigger shapes, Options
  as three lines, Create as three rays. Monochrome, as the game's own marks are.
- **Texts.** "Classic Controller" becomes "DualSense" (a text may not grow). A save state keeps texts as they were put
  right, so each mode also turns the other's name into its own ("Xbox Controller" to "DualSense", "DualSense" to "Xbox pad").
- **Films.** padfilm.cpp's draw_play: a DualSense seen from above in the films' cream and pen (shell, L1 over L2, touchpad,
  Create and Options, four arrows, two sticks, the four marks); the cross lights blue, the circle red. Its points are our
  own, the proportions from a CC0 photo (README).
- **SETUP.** The ICONS setting has Xbox, PlayStation and Wii; with PlayStation the pages' own button hints show the
  marks, L1/R1, and the save-state buttons are named Cross, R1, Options and so on (pad_text).

## After 1.2: the in-between matrices on other cores

At 120 the busiest scene of the last Ally log spent 10 of the renderer's 24 ms a game frame pairing the named matrices with the frame before's
and setting them between the two, anew for each of the three in-between frames. Now (video.cpp, `Plan`) the pairing and the turn between the two
are worked out once per game frame, by one or two other threads, 64 loads at a time; the renderer only copies the results, and helps where one is
not ready. Here, in the town with 3,730 loads a game frame: 11.3 ms to 3.3 of the renderer's, the helper's own work 1.8 ms. Checked by a hash of
each in-between frame's matrices in and out against 1.2's: 526 of 526 frames the same in the town, 456 of 456 in the first dungeon.
WIIKIT_PLANTHREADS=N: so many helpers (0: none).

## 1.3 test 4: a sky that stood still, a shine on the wrong head

Both from Chris's snapshot of the ship.

- **The sky, looking around in first person.** From the real frame to the first in-between one it went its whole step, then stood still for
  three pictures, while the sea and the masts moved evenly: the horizon shimmered. Its matrix was left as the real frame had it, which is done
  with a matrix at 0, 0, 0 or one loaded before the camera, when it has no pair (on the camera itself, as far as anyone could tell). Now
  (`Plan::TURNS`) such a matrix is turned with the camera when it stands still in the world: turned there as the frame before had it, or square to
  the world's axes. We have no save on the ship. Tried in the town with its sky made to be one of these (WIIKIT_SKYTEST=names): without the fix
  it stood still in the same way, with it the pictures are those of the untouched sky (0.03 of 255 apart). WIIKIT_SKY_OLD=1: as before. A snapshot
  now writes each matrix left as it is to log.txt ("snap: ... left as it is"), should it be yet another kind.
- **A pirate's headscarf lighting up for one frame.** The shine on cloth and metal is a small picture of the light, read through a texture
  matrix turned with the head and the camera. Several people share its name. When their number changed (a third pirate came into view), each
  matrix took the nearest of the frame before's by place, and these all have the same place: so simply the first, another head's. In the town,
  over 110 frames, 145 were paired with one turned quite another way; now none. Paired by how they are turned, and only if each is the other's best
  (WIIKIT_SHINE_OLD=1: as before; WIIKIT_SHINELOG=1 lists those that turn far).

## 1.3 test 5: eyes, menus, the small map, belt and sword

- **Eyes that flash in a conversation** (Chris, test 4; snapshot of Dagran on the ship). A speaker is drawn in two steps, first the depth alone,
  then the colour only where the depth is exactly that. The first piece of the second step, the eyes, comes right after a full-screen pass: its
  matrix was loaded before its projection, so it was taken for a flat one and set between the frames in the eye's space, not in the world's. A
  ten-thousandth apart, and the colour was refused everywhere: the sea showed through. Now a projection also counts for the matrices loaded since the
  last draw (WIIKIT_PERSP_OLD=1: as before), and two loads of one frame with the same matrix, to the bit, go to the same place (`plan_like`,
  WIIKIT_SAME_OLD=1). WIIKIT_TWICELOG=frame writes twice.txt: what is drawn, where, and with which depth test.
- **Menu pages** (issue 40). They hang in a 3D room, and the view flies from one to the next. The camera the game names there is the town's, standing
  still, so each panel was a "leap": no in-between frame, 30 pictures a second for the length of each flight. Where nearly all that is not still
  has moved by one and the same step, that step is taken for the camera's (`find_alts`; WIIKIT_ALTCAM_OLD=1, WIIKIT_ALTLOG=1). Through all
  pages: 18,583 leaps before, 772 now. It stays out of ordinary play.
- **Small map** (issue 40). The markers went part of the way, the ground under them (the place's meshes seen from above) stayed with the real frame:
  they shook against it. The ground now moves along (`from_above`; WIIKIT_ABOVE_OLD=1).
- **Belt and sword** (issues 15, 17, 40). What stood still and is suddenly more than 0.6 away was taken for another thing (the copies of a room's
  piece, build 47). A figure's first running step is 0.63: the body was drawn a frame early, the belt and the sword, which moved less, were not. For bones and
  for things there is only one of, the limit is now 3 (WIIKIT_START_OLD=1). And what hangs on a bone goes straight across with it in a turn of more than 28
  degrees a frame, not round the curve (`on_bone`, WIIKIT_ONBONE_OLD=1).
- **White window on an Intel card** (issue 42; OpenGL, version 1.2). The log shows the game running with only the title's background drawn. With OpenGL on
  an Intel driver under Windows, vertices, indices and matrices now go by glNamedBufferSubData, not by memory mapped for good (WIIKIT_PLAIN_BUFFERS=0/1).
  Same pictures here; not proven on such a card. 1.3 uses Vulkan there unless told otherwise.

## 1.3 test 6: bloom without a grid

A tester's pictures: with BLOOM=100 a window's bars stood repeated all over the wall and the beams round it. The glow is the picture at 80x56, drawn over
itself a few of its pixels apart; at our size it held detail finer than those steps. The 80x56 pictures, and those of the rays of light (one channel,
320x224 and 160x112), are now made at the Wii's own size, each pixel the mean of ours (efb_copy, `own_size`; WIIKIT_GLOW_OLD=1: as before). Seen in a
bedroom of the tavern at three times the Wii's resolution: no grid, and round the window as bright as at the Wii's own (116 against 113 of 255; without
bloom 84).

## 1.3 test 7: the sword in the hand, the title's flights

- **The sword still shook now and then** (Chris's snap: Dagran runs, and in every in-between frame the sword lies some 25 pixels off the hand). A drawn
  sword is loaded twice a frame under one name. The rule for a queue of light sheets (build 46) took it for one as its holder stood and breathed: a move of
  0.02 to 0.002 + 1e-4 of its place's coordinates, so only some way off a place's middle. From then on it was "new", without a pair, whenever it moved. Now
  only what comes to another one's place is a queue, and a queue has more than two (WIIKIT_QUEUE_OLD=1: as before; WIIKIT_NEWLOG=1 tells).
- **The title's letters** grow as the camera flies through them. In-between frames moved them but never resized them, so their right end went 10 pixels
  back and 24 forward in turn. A flat picture's size now goes part of the way too (`flat_halfway`; WIIKIT_FLAT_SIZE_OLD=1). Measured on the letters
  at 120: -1.6 and +1.5 pixels a step at their ends, evenly.
- **The title's sparks** fly along with the camera, their corners worked out anew by the game each frame. They were left where the newest frame has them
  while the camera went part of the way: each showed twice. Now they go part of the way too (`spark_halfway`; WIIKIT_SPARK_OLD=1).

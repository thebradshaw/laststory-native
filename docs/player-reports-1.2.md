# What players reported after 1.1, and what was behind it

Found with a player's logs, the issues on GitHub and [TheLastStoryDecomp](https://github.com/TheSoraHD/TheLastStoryDecomp),
which writes the whole game out as readable C++ (its own code is CC0). It builds the European and the American program;
both have the same addresses up to 0x804D13FC, then the American ones are 4 higher up to 0x805BFABC. Nothing of it is
copied here: it is read to know what a function does.

## Slow or uneven on fast PCs

| Seen | Cause | Now |
| --- | --- | --- |
| Two minutes of black window at the start (AMD driver 26.12.1) | the driver takes 0.3 s for each of the 430 effects kept from last time | a driver that slow gets several loaders at once and a progress line; after 25 s play begins, the rest is taken in while little is drawn. The effects used last come first (`used.txt`) |
| Picture blurred until the resolution is changed and changed back | the graphics card was timed without a push to start, so an idle card measured 33 ms and the resolution went down; the wrong value was then remembered | the push is given (`glFlush`), a lone long time counts for nothing, and the value is remembered in a new file |
| Three frames dropped every second, for good, after one long pause | the presenter gave up following the screen when it had once seen a low rate | it learns the screen's rate again after every pause |
| Holds of 85 to 300 ms when something new appears | new effects taken in at once | they wait for a quiet moment on slow drivers (the stand-in is drawn until then) |
| Holds of 90 to 200 ms with the port's own button pictures | drawn when first asked for | drawn faster, in parts, and the aiming pictures ahead of time |

`WIIKIT_TAKEIN_DELAY=ms` imitates a slow driver, `WIIKIT_SLOWLOAD_S` sets the 25 s.

## Pictures in between

- **Hair, belts, jackets, hilts (issues 15 and 17).** Each bone was turned about its own middle, so joints came apart by up
  to 1.9 units between two of the game's frames, and small quick bones were taken for jumps and left behind. A figure's bones (bit 2 of
  the tag, set in `tools/tls.cpp`) now go straight from one place to the other: at most 0.008 units, and 4 left behind
  where it was 159. `WIIKIT_BONES_OLD=1` is the old way.
- **Names on the map and over enemies (issue 15).** Flat pictures stood where the newest frame has them while the scene
  went half the way. The same picture elsewhere on the screen now goes half the way too (`flat_halfway` in video.cpp).
  Measured while the map moves 8 pixels a frame: pictures and map both 4. `WIIKIT_FLAT_OLD=1` is the old way.
- **The status page (issue 15).** Letters lie exactly on their panel; with a floating-point depth buffer some fell behind
  it, in other places in each frame. What is tested but not kept is held four steps nearer.

## Heads turned away (issue 25)

Not a fault. `CharaTask::fn_80175B18` in the decomp: while the story's mode is 0, people within reach look at a point
*behind* themselves as seen from the player (`away = head - other`) and down. In mode 1 they don't react; from mode 2 on
they look at the player.

## Would native versions of the game's functions make it faster?

Sampled in the town (4381 samples of the game's thread at work): of the game's own functions none takes more than 1.1%.
The largest are the sound library's reverb (13%, but the test computer ran the game several times too slow while sound keeps
its pace, so a few percent in real play), the sound mixer and the port's reading of the drawing commands. So there is little to
gain function by function; the renderer and the drivers are where frames are lost.

## In SETUP

- *Extras, Game language*: six languages, all on the American disc (`LANGUAGE`; docs/languages-regions.md).
- *Testing, Effects kept*: in the user folder, or beside the game (`SHADERS=here`), for a slow or full system drive (issue 23).

## Black window with music (OneXPlayer 3, Intel graphics, version 1.0)

Not reproduced: no Intel graphics here and no `log.txt` yet. Two causes fit. 1.0 has the long start-up of the table above (a slow
driver, the window black meanwhile). And the frames are shown from a second OpenGL context that shares the renderer's
textures; [one report](https://community.intel.com/t5/Graphics/Problem-with-OpenGL-context-sharing-in-release-mode-on-Iris-XE/td-p/1546977)
has those black on Intel Iris Xe. So the game now finds out by itself (`wiikit/runtime/video.cpp`):

- **At the start** (`contexts_try`, under 0.1 s here): a picture both ways, a program and a kept program are tried between two contexts.
  Pictures lost: the renderer shows the frames itself (as *Frame timing: Old*). Programs lost: built where they are used.
  Kept programs lost: none are kept. `log.txt`: "the driver between contexts: ...".
- **While playing** (`Look`): once a second the brightest place of the picture as drawn, as handed over and in the window.
  Five seconds black at the handing over: the renderer takes the window. Five seconds black only in the window: the
  sharpening is left out. `log.txt` has the three numbers every ten seconds for the first ten minutes, then every minute.
- `WIIKIT_PRETEND=pictures`, `programs`, `binaries`, `blind` or `upscaler` pretends one of these faults.

If all three numbers are high and the player still sees black, the picture is lost after us (the driver, the screen).
If the first is 0 while the game plays, the drawing itself fails.

The Last Story - native Linux port, EXPERIMENTAL, version 1.3 test 6
=============================================================

An unofficial port of the Wii game, for the USA disc (SLSEXJ) or the European
one (SLSP01, experimental). It is not an emulator: SETUP turns the program on
your own disc into one for your PC.

No game code, pictures, sound or text are in this download. You need your
own disc image of The Last Story, USA or Europe. The game can be played in
English, French, Spanish, German, Italian or Japanese with either (SETUP,
Settings, Extras, Game language).

The Linux and Steam Deck version is experimental: it gets every change of the
Windows version and is checked with it, but it has not been played on a real
Steam Deck or Linux PC yet. Reports are welcome.

On a Steam Deck
---------------
1. Switch to Desktop Mode (Steam button, Power, Switch to Desktop) and copy
   the .tar.gz there. Right-click it, Extract, Extract archive here. It needs
   7 GB free; the internal drive loads faster than a card.
2. Open the new folder and double-click The Last Story Launcher. If it asks,
   choose Execute. It opens on SETUP, where you choose your disc and settings.
3. Choose your disc image (.wbfs, .iso or .rvz). It is checked and unpacked
   into a "game" folder. Do it in Desktop Mode: Game Mode has no window to
   pick a file in.
4. SETUP then builds the game from it, by itself. That takes some minutes, and
   you only do it once. Keep the Deck plugged in and awake.
5. Close it, right-click The Last Story Launcher and choose Add to Steam.
6. Back in Game Mode it is under Non-Steam in your library. In its controller
   settings pick the "Gamepad" layout.

Leave the compatibility tool (Proton) off: this is a Linux program.

On other Linux systems
----------------------
Unpack the .tar.gz and start The Last Story Launcher. It needs a 64-bit
system from 2022 or later (glibc 2.35), and a graphics driver with OpenGL 4.5 (Mesa or NVIDIA's).
Texture packs in .zip or .rar need bsdtar (package libarchive-tools or
libarchive); .7z works as it is. ./add-to-menu.sh puts the game in your
program menu, with its icon.

Saves are in the "nand" folder. For a new version, copy "game" and "nand" over
to its folder and choose Build the game there.

Save states
-----------
A save state keeps the game exactly where it is, in a battle or anywhere else.
  F5             saves the state
  F8             goes back to it, also after closing the game
  Shift and F8   goes back to the one before it
To do it on the controller, open SETUP, Settings, Controls and hold the
buttons you want for each. They are off until you choose them.
There is one state, and the one before it, in the "states" folder. They are
an extra: keep saving in the game as well. Going back to a state does not
undo saves made in the game since. A state fits the same disc files, so one
made with Japanese voices needs them on, and a later version of the port may
not take it; the game's own saves always carry over.

Japanese voices (optional)
--------------------------
Unpack "The Last Story UNDUB patch v1.2", then choose Japanese voices in
SETUP and pick the folder that has "PatchIt!" and "data" in it. It makes an
"undub" folder of about 2.5 GB. Your disc image and the "game" folder are not
changed. The same line switches the voices off and on again.

HD textures (Beta, optional)
----------------------------
Packs made for Dolphin can be added under Texture pack in SETUP's menu:
- Get the UHD pack opens the pack's page on the Dolphin forum. Download the
  DDS version and leave SETUP open: once the file is in your Downloads
  folder, SETUP unpacks it into the texture-packs folder and switches it on.
- Choose a folder is for a pack you have already. You can also drop a folder
  or a .7z or .zip file on the window.
The port's HD texture support was made with "The Last Story HD GUI+ Texture
Pack" by Matrix2525. Thank you! The pack is not in this download; its DDS
version can be added the same way.

Settings
--------
All of these are in SETUP, under Settings. They are kept in settings.txt:

  FPS=auto       auto: 120 on a screen set to 120 Hz or more, otherwise 60.
                 60: smooth motion at the game's original speed.
                 120: twice as smooth. Needs a screen of 120 Hz or more and a
                 fast PC; it drops to 60 on a slower screen and for a while
                 where the PC can't keep up (log.txt says when).
                 30: as on the Wii.
                 native: another way to reach 60. Experimental.
  CONFIRM=A      A: Xbox A (bottom) confirms, B (right) cancels; the top
                 and left buttons work as the Classic Controller's top (X)
                 and left (Y), by position.
                 B: the Wii layout by position (Xbox B confirms).
  ICONS=xbox     the game's button pictures and tutorials show the Xbox
                 pad's buttons, matching CONFIRM. original: the Wii's.
  SCALE=0        Internal resolution. 0 matches your window or screen
                 automatically (4K on a 4K screen in fullscreen), and gives
                 way in small steps while playing where the graphics chip
                 can't keep up. Or set a multiple of the Wii's 640x528, which
                 stays as it is: 1.75 is about 900p, 2 about 1080p, 4 about 4K.
  FULLSCREEN=1   0 starts in a window. F11 toggles it in game.
  SHOWFPS=0      1 shows the frame rate in the title bar. F10 toggles it in game.
  STRAP=0        1 brings back the wrist strap screen.
  LOADING=0      1 brings back the loading notice at screen transitions.
  PRESENT=new    old: frames on the game's own timer, as in build 27.
  PROJFIX=new    old: projected floor textures placed as in build 29
                 (and their moving light shown as in build 30).
  CAMERA=game    old: in-between frames as in build 36 (each piece of
                 the world moved halfway on its own).
  FLASHGUARD=0   1: hold back an in-between frame that flashes (a light
                 shaft or lamp glow). Off by default: it cost smoothness.
  FLASHFIX=0     1: build 45's flash repair. Off by default: it dulled bright
                 areas to a greenish tint (it is kept for comparison).
  AIM=smooth     smooth: the camera eases into and out of aiming (LT, then RT
                 to look closer), over about a third of a second.
                 original: the game's own quick, even steps.
  CROSSBOW=R     while aiming the crossbow, R (RB or RT) fires and A looks
                 closer. A: the game's own way round, A fires.
  PROFILE=0      1: every 10 seconds, log.txt lists which code the game is
                 busy in. For finding slow spots; leave it at 0 otherwise.
  RENDERER=vulkan  how the game talks to the graphics card. Vulkan is new in
                 this version and asks less of the processor. opengl: as before.
                 Where Vulkan is missing the game takes OpenGL by itself, and
                 log.txt says why.
  VSYNC=0        1 makes each frame wait for your screen's refresh. It
                 slowed the game down in build 5, so it is off by default.
  SHADOWS=0      1: always the high-quality shadows (no blocky simplified ones).
  GRADING=1      0: turns off the color-grading pass (a less tinted picture).
  DOF=1          soft: a quarter of the depth-of-field blur.
  GODRAYS=1      half: light shafts at half strength.
                 These four are the Dolphin wiki's visual codes.
  EDGES=1        smooths jagged edges when the picture is smaller than your
                 screen. 0 leaves them.
  BLOOM=100      the glow around bright things, in percent: 100 as the game
                 has it, 50 half as strong, 0 none.
  COPYRIGHT=60   size of the copyright line on the title screen, in percent:
                 100 as on the disc, 0 hides it.
  BATTLESTART=70 size of the BATTLE START label over the button, in percent:
                 100 as on the disc.
  SAVE_PAD=off   buttons on the controller that save a state when held together,
  LOAD_PAD=off   and that load it, such as back+rightshoulder. SETUP writes
                 them for you.
  HINTS=repeat   once: a spoken hint that a battle keeps repeating is heard once
                 per battle. repeat: as on the disc.
  CHEAT_HEALTH=0 The Cheats page, all off by default; 1 switches one on.
  CHEAT_LIVES=0  HEALTH: the party's health stays full. LIVES: a fallen
  CHEAT_SKILL=0  member uses up no life. SKILL: the skill gauge fills at once.
  CHEAT_ARROWS=0 ARROWS: the crossbow never runs out. GOLD: money that comes
  CHEAT_GOLD=0   in fills the purse to 999,999. SPELLS: spells about four
  CHEAT_SPELLS=0 times as fast (enemies' may be too).
  CHEAT_RUN=0    1: the party moves about twice as fast.
  CHEAT_STEAL=0  1: every attack can steal, as the steal skill does.
  CHEAT_EXP=1    experience from battles times 2, 4 or 10.
  UNDUB=0        1: Japanese voices, from the undub patch (see above).
  HDTEX=0        (Beta) own: a texture pack you added, see HD textures below.
                 0: the disc's own.

If something goes wrong
-----------------------
log.txt, next to the launcher, says what the game did, and build-log.txt what the
build did. Please attach them to your report, with what you saw:
https://github.com/thebradshaw/laststory-native/issues
For flicker: press both sticks in together while it shows; a "snap" folder
with pictures appears (the game stops for some seconds).

Credits and licences
--------------------
The Last Story is the intellectual property of its rights holders. This port
is unofficial and not connected with them.
The port is free software under the GNU GPL, version 3; its source is at
https://github.com/thebradshaw/laststory-native
It is built on pc-thelaststory and wiikit by Samuele Voltan (MIT). Smoother
fast movement and part of the renderer's speed come from JS-linger's Android
port (GPLv3): https://github.com/JS-linger/last_story_android_port What else
is in here, by whom and under which licence, is in the "licenses" folder.

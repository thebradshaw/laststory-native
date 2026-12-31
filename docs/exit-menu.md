# The exit menu (Home, Esc)

Home on the pad (the guide button: Xbox, PS, the Ally's), the key file's Home, or Esc opens a panel over the game in
the style of the game's own Options screen (Chris asked for "more like the Settings menu"; the first version followed the
small dialogue boxes): a metal frame, the title (Quit) on its dark head with a blue line under it, the question
"Return to your desktop?" on a blue band, and on the marble below **Continue** and **Exit Game**, the lit one on a dark
blue bar like the Options' chosen setting. Under it, as the game shows its prompts, Back and Select with the pad's
buttons (TLS_ICONS: Xbox, PlayStation or the Classic Controller's). In the game's language (TLS_LANGUAGE, the six on the
disc).

Before, Home and Esc opened the system's "Paused." box, which only the mouse could answer.

## Steering

- Up/Down or Left/Right (D-pad, left stick, the keys of the Classic Controller) light a choice; the game's confirm button
  takes it (A, or B with CONFIRM=B: the Classic's A after the key file's swap), its back button, Home or Esc closes.
- The mouse: over a choice lights it, a left click takes it, a right click closes.
- While it is open the game waits (the renderer takes no more of its frames, as with the old box), the picture is
  darkened a little, F5/F8 and the pad's save-state buttons do nothing, and the game is given no buttons. After it
  closes, the game gets nothing until every button and stick that was held is let go (the press that closed it would
  otherwise go on into the game).
- Exit Game ends the program as the old box's Quit did (log.txt: "the exit menu: Exit Game").

## Where

- `wiikit/runtime/video.cpp` (in `patches/wiikit-local.patch`): `menu_open`, `menu_steer` (in `update_pad`),
  `draw_menu` (by whichever thread shows frames, beside the save states' messages), the Esc and Home handling in
  `video_run`. `video_set_menu_painter` (video.h): without a painter Home and Esc open the system box as before.
- `tools/exitmenu.cpp`: the picture (drawn on the CPU when the lit choice or the window's size changes), the words in
  six languages. `tools/tls.cpp` hands it the game's language.
- Nothing of it is in the game's memory or in a save state; a state can't be taken or put back while it is open.

## Fonts

Cormorant SC (the title and the choices, already in `setup/fonts` for the launcher), Questrial (the other letters) and
Noto Sans JP (Japanese), all SIL Open Font License (`setup/fonts/*-OFL.txt`), cut down with
fontTools to what the menu needs:

    pyftsubset Questrial-Regular.ttf --unicodes="U+0020-007E,U+00A0-00FF,U+2019,U+2026" --layout-features=kern --output-file=Questrial-menu.ttf
    fonttools varLib.instancer "NotoSansJP[wght].ttf" wght=500 -o NotoSansJP-500.ttf
    pyftsubset NotoSansJP-500.ttf --text="終了デスクトップに戻りますか？つづけるゲームを終了決定戻る" --no-hinting --layout-features='' --output-file=NotoSansJP-Medium-menu.ttf

A new Japanese word needs the second font cut again with it.

## Tested

Here, in software rendering (Xvfb), with the city save: opened on the title screen, the Load screen, while loading and
while walking in the city; the picture holds still while it is open; the stick and B held through closing reach the
game only once let go; F5 refused while open; left click on Continue, right click, Esc, keyboard Down and Enter on Exit
Game (the program ended). Not yet on a real pad, on Windows or the Ally.

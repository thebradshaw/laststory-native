# Languages and other regions' discs

## Six languages on every disc

The American disc (SLSEXJ) holds the game's text in six languages, each with its own menus, pictures with
words in them and fonts: `pack/filesystem` has `boot/common_text_xx.u16`, `game_message/…_xx.u16`, the
`data/d2anime` menus (`.d2b`, `d2a_text_xx.u16`), `…_xx.texture` and `font_…_xx.gly` for `jp en de fr es it`
(about 17 MB each). The tutorial films `movie/tt005` to `tt009` have `_de _es _fr _it` copies.

The program keeps the language as an index into its suffixes "_jp _en _de _fr _es _it" (80731460) at
-0x6800(r13), set once at the start by `Language_Set` (8006BA54) with the console's language (SCGetLanguage,
whose numbers are in the same order). The American `main` turns 0, Japanese, into English before that
(8047A548), so a Japanese console would get English; German and Italian it lets through.

**In SETUP**: *Settings, Extras, Game language*: English, Français, Español, Deutsch, Italiano, Japanese
(`LANGUAGE`). SETUP gives the game `--language` (the console's language, which picks the HOME menu's) and
`TLS_LANGUAGE`, which `tools/tls.cpp` hands to `Language_Set` in place of the console's. Japanese voices are the
undub patch, a choice of their own; with both, the game is as it was in Japan, but for the names (the undub
patch's text changes are in English only).

**What the port changes in the game's words, in each language**
- Button names (`tools/icons.cpp`, with Xbox pictures): the Control Stick becomes the Left Stick (German and
  Italian keep the English name, as the game does), "Stick directionnel", "palanca de control" and
  コントロールスティック the same; the Classic Controller becomes the Xbox Controller (Manette Xbox, Mando Xbox,
  Controller Xbox, Xboxコントローラ); the +Control Pad the D-pad (la cruceta, croce direzionale, 方向パッド; the
  German Steuerkreuz is the D-pad's name already). The Seek Mode line made shorter for RT is English only.
- HOME menu: its "Wii Menu" button reads "Exit Game" in each language (`tools/hbm-label.py`; IPAGothic for
  ゲーム終了), and its question asks about the desktop in English, German, French, Spanish and Italian. Its font
  has only the glyphs of its own messages, so the words use only those; the Japanese question stays, its kana
  are not in the font.
- BATTLE START (`BATTLESTART`): the label is made smaller in every language (KAMPF BEGINNEN, COMBATTRE,
  COMENZAR COMBATE, COMBATTI!, and their RESUME forms).

**Tested** (USA disc, Linux, software rendering): Japanese with the city save, to the title, the load page
(its question, the save's summary and the button help in Japanese) and the city; German to the title (DRÜCKE);
Spanish with Xbox buttons into the city and the HOME menu. Not tested: every scene, the tutorials in each
language, the undub patch with another language.

## The European disc (SLSP01): experimental

The same build as the American one but for six online functions (TheLastStoryDecomp, which builds both, in its
`docs/version-usa.md`): one of them, MP::Manager2's constructor, is an instruction shorter (804D0328), so the
code from 804D13FC to 805BFABC sits 4 bytes lower; the other sections, the SDK and the data are where they are.
The port's addresses are the American program's; four of them are in that stretch (StrapTask_Update,
NewTitleTask_Update, THPPlayer_DecodeNext and one of tls-resume.txt's). `tools/region.py` knows both programs
by their SHA-1 and moves those addresses: `names.py` uses it for `names-manual.tsv`, `build.sh` and
`kit/build-game.py` for `tls-resume.txt`. The rest of `tools/tls.cpp` uses data addresses or code below
804D13FC, the same on both.

SETUP takes SLSP01 images, checks the unpacked `main.dol` against both SHA-1s, builds the program again when the
disc's region changes, and takes the undub patch's EU deltas for a European disc (the patch has `NA` and `EU`).

Not tried: nobody here has a European disc. Things that could still differ: the European disc's files (its
textures' hashes, for the button pictures and HD packs), the 50 Hz start (wiikit sets EuRGB60, as for the
upstream port, which was made on this disc), and the cheats' Gecko codes (the Dolphin wiki gives them for both).

## The Japanese disc (SLSJ01): not supported

An older build (January 2011): its program is laid out differently, and the Dolphin wiki's codes for the other
two crash on it. Supporting it means finding each of the port's addresses (about 110 functions and 30 data
addresses) in that program and trying it, which needs the disc. SETUP says so, and points to Japanese under
Game language, which gives the same text from the USA or European disc.

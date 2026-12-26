# The Dolphin wiki's codes for The Last Story

From the Dolphin Emulator Wiki page "The Last Story" (CC BY-SA, last edited 11 June 2026), as
Chris pasted it on 2026-12-03. Gecko `04` codes write a 32-bit word at `0x80000000 | (addr & 0x01FFFFFF)`,
`20` is "if equal", `C2` inserts code at an address. The page lists them for NA/EU (SLSEXJ, SLSP01).

## Visual (taken as settings: tools/tls.cpp writes them every frame)

| Setting | Address | Value | Default | Effect |
|---|---|---|---|---|
| SHADOWS=hq | 80C94C70 | 00000000 | ? | no blocky "simplified" shadows, always the high-quality ones (sergx12) |
| GRADING=0 | 80C94B84 | 00000000 | ? | no color-grading post pass (sergx12) |
| DOF=soft | 80C9495C, 80C94960, 80794DA0, 80794DA4 | 3EC00000 (0.375) | 3FC00000 (1.5) | depth-of-field radius a quarter (sergx12) |
| GODRAYS=half | 80880E2C | 42FF0000 (127.5) | 437F0000 (255) | light shafts at half intensity (sergx12) |

Bloom: the page has no code (Dolphin uses a graphics mod), but the engine has its own switch. The settings block
at -0x6718(r13) holds the debug menu's "Bloom" page: +0x54 enabled, +0x64 "Strength" (how many times the glow is
added on), +0x68 "Strength Scale", +0x6C/+0x70 blur width and height, +0x8C.. three colours with bias and scale.
Each area sets them. BLOOM=0 to 100 in settings.txt (TLS_BLOOM, percent): below 100 the scale is multiplied for
the length of the pass (800A9E64, atn::PostFxBloom); at 0 the pass is not put up at all (800A9558).
The areas seen so far (tavern, city, cave) add it once at 1.00.

## 60 FPS (native; for reference: our 60 is now the in-between frame, the game stays at 30)

```
04C94DB0 0000003C // 60 fps
04C94C04 3F000000           (0.5: the speed)
04885a08 3F860000 //Camera editable
04885a50 3F333333 // Aim camera
C213CC80 00000002 // Separate movement logic
C00303A4 EC000024
60000000 00000000
C213CB74 00000002 //Move speed
396106B0 C0A29408
EC420172 00000000
04881A08 3EAC8B44 // Shuffle speed
C23B6A14 00000002 // Fix speech
7C631A14 907F0058
60000000 00000000
C21F68C8 00000002 // Fix UI animations
C0030054 C0428668
EC0000B2 00000000
C21F4418 00000002
C0428668 EC0000B2
C04300A0 00000000
2087FE78 00000001 // 30 fps cutscenes
04C94DB0 0000001E
04C94C04 3F800000
E0000000 80008000
```

Known issues listed: crashes on JP, the rolling second boss and other unique enemy actions at
double speed, rare dialogue issues. 8013CC80 is the same movement read our measurements found
(build 18/19); 803B6A14 is in the message window code (speech), 801F68C8/801F4418 in D2A_Task
(UI animations).

## Other notes

- Shader compilation stutter: one of the worst games for it (Dolphin: ubershaders / compile before
  start). Ours: shader cache + programs linked before play.
- Green line at the bottom unless Immediately Present XFB (Dolphin-specific).
- HD texture packs exist (lunarEcho21 UHD, linckandrea HD, Matrix2525 HD GUI): a texture
  replacement loader would let players use them.

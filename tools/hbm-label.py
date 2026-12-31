#!/usr/bin/env python3
"""Draws the HOME menu's "Exit Game" button label (replacing "Wii Menu") in each of the game's languages and
writes them as GX I4 textures in a C array, tools/hbm-exit-label.inc, which tls.cpp writes over the label in the
menu's archive once it is loaded.

The original is white text, 22 px cap height, centred at x 120 on a 240x64 I4 texture; this matches it with
FreeSans (IPAGothic for Japanese), narrower where a language's words would not fit. The order is the game's:
Japanese, English, German, French, Spanish, Italian. Needs Pillow."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

LABELS = [("ゲーム終了", "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf"),
          ("Exit Game", "/usr/share/fonts/truetype/freefont/FreeSans.ttf"),
          ("Spiel beenden", "/usr/share/fonts/truetype/freefont/FreeSans.ttf"),
          ("Quitter le jeu", "/usr/share/fonts/truetype/freefont/FreeSans.ttf"),
          ("Salir del juego", "/usr/share/fonts/truetype/freefont/FreeSans.ttf"),
          ("Esci dal gioco", "/usr/share/fonts/truetype/freefont/FreeSans.ttf")]
W, H, S, CAP, TOP, ROOM = 240, 64, 4, 22, 21, 216


def draw(text, path):
    im = Image.new("L", (W * S, H * S), 0)
    d = ImageDraw.Draw(im)
    e = d.textbbox((0, 0), "E", font=ImageFont.truetype(path, 30 * S))
    f = ImageFont.truetype(path, round(30 * S * CAP * S / (e[3] - e[1])))
    bb, e = d.textbbox((0, 0), text, font=f), d.textbbox((0, 0), "E", font=f)
    if bb[2] - bb[0] > ROOM * S:                   # too wide: drawn wide, then pressed together
        wide = Image.new("L", (bb[2] - bb[0] + 8 * S, H * S), 0)
        ImageDraw.Draw(wide).text((4 * S - bb[0], TOP * S - e[1]), text, fill=255, font=f)
        wide = wide.resize((ROOM * S, H * S), Image.LANCZOS)
        im.paste(wide, ((W - ROOM) * S // 2, 0))
    else:
        d.text((W * S / 2 - (bb[2] - bb[0]) / 2 - bb[0], TOP * S - e[1]), text, fill=255, font=f)
    px = im.resize((W, H), Image.LANCZOS).load()
    out = bytearray()                              # I4: 8x8 tiles, 2 pixels a byte, high nibble first
    for by in range(0, H, 8):
        for bx in range(0, W, 8):
            for y in range(8):
                for x in range(0, 8, 2):
                    a, b = ((px[bx + x + i, by + y] + 8) // 17 for i in (0, 1))
                    out.append(min(a, 15) << 4 | min(b, 15))
    return out


text = ['// The HOME menu\'s "Wii Menu" button label redrawn, %dx%d GX I4, one for each language (tools/hbm-label.py).' % (W, H)]
for label, path in LABELS:
    out = draw(label, path)
    text.append("{  // %s" % label)
    text += ["    " + ",".join("0x%02X" % v for v in out[i:i + 24]) + "," for i in range(0, len(out), 24)]
    text.append("},")
Path(__file__).with_name("hbm-exit-label.inc").write_text("\n".join(text) + "\n", encoding="utf-8")

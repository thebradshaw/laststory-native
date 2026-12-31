# Cheats

SETUP's last settings page. Chris asked for a Cheat menu (2026-12-27) without a list in mind; The Last Story has no
cheats of its own, so these are the Gecko codes posted for the USA disc (SLSEXJ) on the WiiRd forum, "The Last Story
[SLSEXJ]" (https://wiird.gamehacking.org/forum/index.php?topic=9431.0): lee4's list (ported from a Japanese site,
marked untested there; Arudo confirmed the arrows) and Kaoru's health code.

A Gecko code writes instructions into the game's memory. The port runs the game's program translated to C++, so
`tools/cheats.py` makes each code's change in the translation instead, behind a switch, after `counters60.py`:
`if (tls_cheat(N)) { the code's instruction } else { the game's own }`. `tools/cheats.cpp` reads the switches from
TLS_CHEATS once (SETUP writes it, e.g. `health,lives,exp=4`) and says which are on in log.txt. Each site is checked
against the word the code replaces first; with every switch off the game runs as on the disc.

| Setting | Code | Address | What changes |
|---|---|---|---|
| CHEAT_HEALTH | Kaoru, "HP doesn't decrease" | 8012C620 | where a character's HP (+4) is held to its maximum, one whose first word is 0 (the party) gets the maximum |
| CHEAT_LIVES | lee4, 0412DF48 38030000 | 8012DF48 | a fallen character's lives (+0x224) are not counted down |
| CHEAT_SKILL | lee4, "Skill gauge fills to max" | 8012E8C8 | the gauge (+8) stores its maximum (f4) when it gains |
| CHEAT_ARROWS | lee4, "Never run out of arrows" | 801EA100 | a shot takes 0 arrows from the bag |
| CHEAT_EXP=2/4/10 | lee4, "EXP multiplier" | 80449E24 | a battle's experience (+0x8C of each result) times the factor |
| CHEAT_GOLD | lee4, "Sell weapons to max out gold" | 8044D6A0 | the add-money function (gold at +0x6000) always stores the cap, 999,999 |
| CHEAT_SPELLS | lee4, "Spell casting speed x4" | 8010CBD8, 801A3528 | the casting-speed bonus (ability 0x2B, sum by 80134168) reads 300 |
| CHEAT_RUN | lee4, "Move speed x2" | 8010CA68 | the movement-speed bonus (ability 0x1B) reads 100 |
| CHEAT_STEAL | lee4, "Steal items while attacking" | 800FE25C | the check for the steal ability (0x3C) always passes |

Run and steal came later (Chris: "let's see if they behave"). With more than 7 rows a page's rows move closer together.
Left out: the equipment-anywhere code (needs a button combination), counters of bumps and falls, and Kaoru's Japanese-only codes
(shop prices, upgrades without materials). Pointer codes (gold through 8087F4F0) were not needed.

Nothing is kept outside the game's memory, so save states carry the cheats' effects by themselves.
Tested: the build, the sites patched (8 of 8), SETUP's page, the game started with all on (see the PR). Not tested: each
effect in play.

# RetroAchievements

The Last Story's achievement set on RetroAchievements ([game 27](https://retroachievements.org/game/27): 109
achievements, the USA and European discs) works with this port, in **casual mode only**.

## RetroAchievements' rules for ports

Since December 2026 RetroAchievements lets recompilations and decompilations connect without asking first
([Recomps & Decomps](https://github.com/RetroAchievements/docs/blob/main/docs/general/recomps-and-decomps.md)), on
these terms, which the port keeps:

- Casual mode only: `rc_client_set_hardcore_enabled(client, 0)` right after the client is made, never 1. No hardcore
  unlocks and no leaderboards (those are hardcore only).
- The original game's set, as it is. The conditions are rcheevos' to evaluate, on the console's memory; the port
  never holds any of its own.
- The player's own disc, named by its RetroAchievements hash (never a game number written in).
- Its own User-Agent: `TheLastStory-Native/<version> (<system>) rcheevos/<version>`. Until RetroAchievements' RAdmin
  account has it on file, the site shows an "Unknown Emulator" warning with each session; a message on the site to
  RAdmin with the User-Agent and a link to this repository clears it.
- Only the login token is kept, never the password. Problems with the achievements in the port go to this
  repository's issues, not to RetroAchievements.

## How it fits together

- **The launcher** (`setup/retro.cpp`, under the Achievements line of the menu) signs in with the name and
  password once and keeps the name and token in `retroachievements.txt` (apart from `settings.txt`, which players
  send with bug reports). It asks RetroAchievements whether it knows the disc. Two switches: RetroAchievements (`RA`), and
  their messages in the game (`RA_MESSAGES`). The port's own achievements (docs/achievements.md) work apart from these.
- **The disc's hash** is made by `tools/rahash` (Rust, with nod: every format nodtool reads) when the launcher
  unpacks the disc, into `disc-hash.txt`. A disc unpacked by an older version is named on the same page (Choose
  disc), without unpacking it again.
- **The game** (`tools/achievements.cpp`) gets `TLS_RA_USER`, `TLS_RA_TOKEN` and `TLS_RA_HASH` from the launcher,
  signs in with the token and loads the set by the hash. `rc_client_do_frame` runs at each of the console's
  retraces (`atnGfx_PreRetrace`, 60 a second whatever the picture's frame rate), `rc_client_idle` while the game is
  held. An unlock is shown in the save states' strip at the bottom of the picture. Loading a save state resets the
  achievements' progress (`rc_client_reset`).
- **Memory.** RetroAchievements numbers the Wii's memory as MEM1 from 0 (24 MiB) and MEM2 from 0x10000000 (64 MiB).
  wiikit keeps both as the console does, big-endian, at `g_mem + 0x80000000 + address`: `read_memory` copies from
  there.
- **Web requests** (`tools/http.cpp`): WinHTTP on Windows; elsewhere the system's libcurl, opened when first
  needed (without it there are simply no achievements).

The achievements stay off with the frame rate "60 by the game" and the slow motion test: those change the game's
own frame counts, which some achievements count.

## The disc's hash

rcheevos' Wii hash reads the disc's first header, its region, each data partition's title metadata, and the 32 MB
from byte 0x20000 of the *disc* (it takes the partition's data offset from the disc's start). On a real disc that
area holds the update partition. Most .wbfs files are made without it (their partition table lists one partition),
so their hash is not one RetroAchievements knows; Dolphin has the same limit. A full .iso or .rvz dump works.

- USA (Redump): `fc7995d35ae54413420bf2e795d61049`
- Europe (Redump): `c6ad0865f0abffc0e64cd26cd6ef3569`

## Testing without the site

`SETUP_RA_HOST=http://127.0.0.1:8765` points the launcher, and the game through it (`TLS_RA_HOST`), at another
server. A stand-in that answers `login2`, `gameid`, `achievementsets`, `startsession`, `awardachievement` and `ping`
is enough to see a sign-in, a set load and unlocks (`h=0` on every unlock).

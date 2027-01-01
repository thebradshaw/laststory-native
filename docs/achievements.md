# Achievements

The port has achievements of its own: 37 of them, kept on the player's PC, with no account and nothing sent
anywhere. They are this project's own list (names and conditions): RetroAchievements' set for The Last Story
may not be copied into a port (its terms forbid writing its conditions into the program), and it stays available
as an optional extra for players with a full disc dump (`docs/retroachievements.md`).

## The list

`tools/achievement_list.h`, shared by the game and the launcher. An achievement's `id` is what the file keeps:
never change one (add new ones instead).

| Kind | What the game is watched for |
|---|---|
| Story (19) | The story's point: the progress object (pointer at -0x6290(r13), 0x8087F430) +0x10D0, as 101000 for Act 1's first chapter, 604000 for the last. The points are those of the game's own save-screen story log (`database/saveload/story_log_message_en.u16`, start and end of each entry). Reached once the number is at least the one in the list, so loading a later save counts what came before it. |
| Gold (3) | The gold carried: the inventory (pointer at -0x61D0(r13), 0x8087F4F0) +0x6000, 999,999 at most. |
| Counts (11) | How many times one of the game's screen animations came up after a second without it: `ui_result_exp_op` (the battle results), `ui_headshot`, `ui_steal`, `ui_gameover`, `ui_upgrade00`/`01` (a smith's upgrade), `ui_player_lvup` (Zael's level going up). Seen in `tls.cpp`'s `d2a_draw`. |
| Hours (3) | Time played with a game started or loaded, counted by the port. |

The setter of the story point is at 80370094 (it warns "rollback chapter"); the global flags (4096 words) follow it
at +0x10E4 (GetGlobalFlag 80370174).

## How it fits together

- **The game** (`tools/local_achievements.cpp`) gets `TLS_ACHIEVEMENTS=achievements.txt` from the launcher
  (nothing without it). It looks twice a second, unlocks what has come true, shows "Achievement: <name>" in the
  save states' message strip (not with `TLS_ACH_MESSAGES=0`) and writes the file at once; the counters are written
  every minute as well. With any cheat on (`TLS_CHEATS`) nothing unlocks and nothing is counted. `TLS_ACH_LOG=1`
  puts what it sees in log.txt every 10 seconds.
- **The file**, `achievements.txt` beside the launcher: `id=YYYY-MM-DD HH:MM` for each unlock and `count.<name>=N`
  for the counters (`count.seconds`: time played). Ids it doesn't know (from a later version) are kept.
- **The launcher**: the Achievements line of the menu (how many are unlocked) opens a page with two switches
  (`ACHIEVEMENTS`, `ACH_MESSAGES`, both on at first), the RetroAchievements page, and the list with the dates and
  each counter's progress.

## Testing

`achievements.txt` with `count.seconds=3585` unlocks "Settling In" a quarter of a minute into a new game.

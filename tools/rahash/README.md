# rahash

`rahash DISC` prints the RetroAchievements hash of a Wii disc image, the way rcheevos makes it (`rc_hash` for
the Wii), so that the game can name the player's disc to RetroAchievements. It reads every format nod reads (ISO,
WBFS, RVZ, WIA, CISO). The launcher runs it when it unpacks a disc, and keeps the answer in `disc-hash.txt`.

    cargo build --release          (Windows: --target x86_64-pc-windows-gnu; macOS: as nodtool, docs/macos.md)

Checked against rcheevos' own `rc_hash_generate` on the same images: the same hashes.

A note for players: rcheevos' Wii hash takes in the disc's update partition. Most .wbfs files are made without it,
so RetroAchievements does not know them; a full .iso or .rvz dump works.

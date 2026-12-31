# Icon

Original artwork for this port (no game art or logo used): a silver serif L in
SETUP's font (Cormorant SC, `setup/fonts`), with the moon in its corner and a
shooting star, on a violet night sky.

- `icon.svg`: the full design, 1024 x 1024.
- `icon-small.svg`: the same without the underline and petals, used for 48 px and below.
- `icon.ico`: Windows icon, 16, 24, 32, 48, 64, 128 and 256 px.
- `icon-512.png`, `icon-256.png`: square PNGs (store listings, Linux).

To redraw the PNGs, open the SVGs in Chromium (Playwright) from this folder so
the font path resolves, and screenshot them at 1024 x 1024.
- `launcher.rc`, `game.rc`: the Windows programs' icon, manifest (`program.manifest`) and version details, for
  `The Last Story Launcher.exe` (SETUP) and `wiiboot.exe` (the game).

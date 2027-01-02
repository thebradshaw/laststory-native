#!/usr/bin/env bash
# Puts a release together: tools/kit/package.sh windows|linux OUT_DIR
# Needs what make-kit.sh needs, and: SETUP_BIN (SETUP's program, "The Last Story Launcher[.exe]"), TOOLS (nodtool, rahash from tools/rahash, 7zr, on Linux xdelta3),
# FONTS (Dolphin's Sys/GC: its free fonts and dsp_coef.bin), SHADERS (a sources2 folder: the renderer's own
# shader sources, collected while playing), LICENSES (the licence texts named in tools/kit/package/KIT.txt)
set -euo pipefail
SYS=$1 OUT=$2
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
: "${SETUP_BIN:?}" "${TOOLS:?}" "${FONTS:?}" "${SHADERS:?}" "${LICENSES:?}" "${BUILD:?}"
mkdir -p "$OUT"/{bin,config,fonts,tools,shadercache,licenses}
"$ROOT/tools/kit/make-kit.sh" "$SYS" "$OUT/kit"
# Never named SETUP: Windows takes such a file for an installer, and virus scanners look harder at it
if [ "$SYS" = windows ]; then cp "$SETUP_BIN" "$OUT/The Last Story Launcher.exe"; else cp "$SETUP_BIN" "$OUT/The Last Story Launcher"; fi
if [ "$SYS" = windows ]; then
  cp "$BUILD"/SDL3.dll "$OUT/bin/" 2>/dev/null || cp "${SDL3_DLL:?}" "$OUT/bin/"
  cp "$TOOLS"/{nodtool,rahash,7zr}.exe "$OUT/tools/"
else
  cp "$TOOLS"/{nodtool,rahash,7zr,xdelta3} "$OUT/tools/"
  cp "$ROOT/art/icon/icon-256.png" "$OUT/icon.png"
  convert "$ROOT/art/icon/icon-256.png" -resize 128x128 "$OUT/bin/icon.bmp"
  install -m 755 "$ROOT/tools/kit/package/add-to-menu.sh" "$OUT/"
fi
sed 's/\r$//' "$ROOT/tools/kit/package/README-$SYS.txt" | if [ "$SYS" = windows ]; then sed 's/$/\r/'; else cat; fi > "$OUT/README.txt"
cp "$ROOT"/config/{counters60,keys-confirm-a,keys-confirm-b}.txt "$OUT/config/"
cp "$FONTS"/{font_western,font_japanese,dsp_coef}.bin "$OUT/fonts/"
cp -r "$SHADERS" "$OUT/shadercache/sources2"
# The states each shader is drawn in, collected while playing (hashes and settings only): the graphics card's programs are built ahead
if [ -n "${VULKAN_STATES:-}" ]; then cp "$VULKAN_STATES" "$OUT/shadercache/vulkan-states-known.txt"; fi
cp "$LICENSES"/*.txt "$OUT/licenses/"
cp "$ROOT/tools/kit/package/KIT.txt" "$OUT/licenses/"
cp "$ROOT"/licenses/{rcheevos,nod}-MIT.txt "$OUT/licenses/"
cp "$ROOT"/setup/fonts/*-OFL.txt "$OUT/licenses/"           # (the fonts inside the launcher and the game: KIT.txt)
# Nothing of the game's: no program of its, no names, no pictures, no disc files
bad=$(find "$OUT" \( -iname 'wiiboot*.exe' -o -name wiiboot -o -name 'symbols.tsv' -o -name 'recomp_*' -o -iname '*.dol' -o -iname '*.dds' -o \( -iname '*.png' ! -path "$OUT/icon.png" \) \
  -o -iname '*.pk' -o -iname '*.sel' -o -iname '*.rso' -o -iname '*.brstm' -o -name game -o -name nand -o -name undub \) | head)
[ -z "$bad" ] || { echo "not for a release: $bad" >&2; exit 1; }

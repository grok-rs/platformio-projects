#!/usr/bin/env bash
# Exports the schematic and the breadboard benches of the study page (lessons/mp3, section 08): schematic + bench A stacked
# into docs/wiring.png (compose.py), bench B to docs/breadboard-ldr.png, so the
# README and the site show the same wiring (the site's wiring is checked by tools/site-check/wires.mjs). Run from anywhere.
set -euo pipefail
cd "$(dirname "$0")/../../.."
OUT="$PWD/esp32-s3-encoder-servo/docs"
shot() {  # <selector> <out.png> <width px>
  JS="const s=document.querySelector('$1'); s.setAttribute('data-shot',''); for (const e of document.body.children) e.style.visibility='hidden'; document.body.appendChild(s); s.style.cssText='visibility:visible;position:absolute;left:0;top:0;width:$3px;height:auto;max-width:none;max-height:none;z-index:99999;background:#fff;padding:12px'; document.documentElement.style.background='#fff'; document.body.style.background='#fff'; window.scrollTo(0,0);"
  node tools/site-check/elshot.mjs lessons/mp3/ '[data-shot]' "$2" --width $(($3 + 100)) --theme light --wait 900 --js "$JS"
}
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
shot '#dual-mp3 [data-view="sch"] svg' "$TMP/schematic.png" 1300
shot '#bb-a' "$TMP/breadboard.png" 1400
python3 esp32-s3-encoder-servo/docs/tools/compose.py "$TMP/schematic.png" "$TMP/breadboard.png" "$OUT/wiring.png"
shot '#bb-b' "$OUT/breadboard-ldr.png" 1400
echo "done"

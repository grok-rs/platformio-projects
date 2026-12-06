#!/usr/bin/env bash
# Exports the schematic and the breadboard bench of the study page (lessons/3-5, section 08) to docs/*.png, so the
# README and the site show the same wiring (the site's wiring is checked by tools/site-check/wires.mjs). Run from anywhere.
set -euo pipefail
cd "$(dirname "$0")/../../.."
OUT="$PWD/esp32-s3-servo-pot/docs"
shot() {  # <selector> <out.png> <width px>
  JS="const s=document.querySelector('$1'); s.setAttribute('data-shot',''); for (const e of document.body.children) e.style.visibility='hidden'; document.body.appendChild(s); s.style.cssText='visibility:visible;position:absolute;left:0;top:0;width:$3px;height:auto;max-width:none;max-height:none;z-index:99999;background:#fff;padding:12px'; s.querySelectorAll('.kb-pill.lvl').forEach((e)=>e.remove()); document.documentElement.style.background='#fff'; document.body.style.background='#fff'; window.scrollTo(0,0);"
  node tools/site-check/elshot.mjs lessons/3-5/ '[data-shot]' "$2" --width $(($3 + 100)) --theme light --wait 900 --js "$JS"
}
shot '#dual-srv [data-view="sch"] svg' "$OUT/schematic.png" 800
shot '#bb-srv' "$OUT/breadboard.png" 1400
echo "done"

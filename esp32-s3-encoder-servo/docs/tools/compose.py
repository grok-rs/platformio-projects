#!/usr/bin/env python3
"""Stacks the schematic over the breadboard into one picture (docs/wiring.png) with a title over each half.
Both are exported by export.sh at the same width; labels (R1, VT1, …) are the same in both, so they can be matched."""
import sys
from PIL import Image, ImageDraw, ImageFont

sch, bb, out = sys.argv[1:4]
A, B = Image.open(sch).convert('RGB'), Image.open(bb).convert('RGB')
W = max(A.width, B.width)
font = ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf', 40)
note = ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf', 26)
HEAD, GAP = 80, 40
img = Image.new('RGB', (W, HEAD + A.height + GAP + HEAD + B.height), 'white')
d = ImageDraw.Draw(img)
y = 0
for title, sub, im in (('Схема', 'позначення ті самі, що на макетці', A),
                       ('Макетка', 'завдання 1–3: серво, сейф, калькулятор', B)):
    d.text((24, y + 18), title, font=font, fill='#1d1d1f')
    d.text((24 + d.textlength(title, font=font) + 24, y + 32), sub, font=note, fill='#6b6b70')
    img.paste(im, ((W - im.width) // 2, y + HEAD))
    y += HEAD + im.height
    if im is A:
        d.line((24, y + GAP // 2, W - 24, y + GAP // 2), fill='#d6d6da', width=2)
        y += GAP
img.save(out, optimize=True)
print('saved', out, img.size)

#!/usr/bin/env python3
"""Stacks the schematic over the breadboard into one picture (docs/wiring.png) with a title over each half.
Both are exported by export.sh at the same width; labels (R1, VT1, …) are the same in both, so they can be matched."""
import sys
from PIL import Image, ImageDraw, ImageFont

sch, bb, out = sys.argv[1:4]
# Legend: what each label means (same list as the «Позначення» table on lessons/mp3, section 08).
LEGEND = [
    ('U1', 'плата ESP32-S3 (N16R8)'), ('ENC1', 'енкодер KY-040: CLK, DT, кнопка SW'),
    ('M1', 'сервопривід SG90, живлення 5 В'), ('C1, C2', '2 × 100 мкФ паралельно на шині 5 В'),
    ('R1', 'резистор 1 кОм у базу VT1'), ('VT1', 'транзистор 2N2222 — ключ зумера'),
    ('BZ1', 'пасивний зумер'), ('VD1', 'діод 1N4007 паралельно зумеру'),
    ('R3', 'резистор 10 кОм у базу VT2'), ('VT2', 'транзистор BC547B — ключ реле'),
    ('R4', 'резистор 10 кОм: IN реле до 5 В'), ('K1', 'модуль реле 5 В'),
]
LETTERS = ['Літера — тип деталі: R — резистор, C — конденсатор, VT — транзистор, VD — діод,',
           'BZ — зумер, K — реле, M — двигун, U — модуль, ENC — енкодер; цифра — номер.']

A, B = Image.open(sch).convert('RGB'), Image.open(bb).convert('RGB')
W = max(A.width, B.width)
font = ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf', 40)
note = ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf', 26)
HEAD, GAP = 80, 40
tag = ImageFont.truetype('/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf', 28)
ROW, COLS = 50, 2
LEG = GAP + HEAD + ROW * ((len(LEGEND) + COLS - 1) // COLS) + 20 + 38 * len(LETTERS) + 20
img = Image.new('RGB', (W, HEAD + A.height + GAP + HEAD + B.height + LEG), 'white')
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
# legend under the breadboard: a rounded tag like on the drawing, then what it is
d.line((24, y + GAP // 2, W - 24, y + GAP // 2), fill='#d6d6da', width=2)
y += GAP
d.text((24, y + 18), 'Позначення', font=font, fill='#1d1d1f')
y += HEAD
colw = (W - 48) // COLS
for i, (ref, what) in enumerate(LEGEND):
    x0, y0 = 24 + (i % COLS) * colw, y + (i // COLS) * ROW
    tw = d.textlength(ref, font=tag)
    d.rounded_rectangle((x0, y0, x0 + tw + 28, y0 + 40), radius=9, fill='white', outline='#9a9aa0', width=2)
    d.text((x0 + 14, y0 + 2), ref, font=tag, fill='#1d1d1f')
    d.text((x0 + 170, y0 + 3), what, font=note, fill='#1d1d1f')
y += ROW * ((len(LEGEND) + COLS - 1) // COLS) + 10
for k, line in enumerate(LETTERS):
    d.text((24, y + 38 * k), line, font=note, fill='#6b6b70')
img.save(out, optimize=True)
print('saved', out, img.size)

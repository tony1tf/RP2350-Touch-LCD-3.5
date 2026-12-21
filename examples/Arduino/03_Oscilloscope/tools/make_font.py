#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 tony1tf
#
# Generates font_aa.h, the anti-aliased text font used by the oscilloscope sketch.
#
# The glyphs are rasterised from Noto Sans Mono, licensed under the SIL Open Font
# License 1.1 (see OFL.txt).  Only the pixel coverage is written out as a C array:
# no font file is distributed, and the OFL permits derived data provided its licence
# travels with it.  The typeface is downloaded on demand so the repository does not
# carry a 1.7 MB binary.
#
# Two things matter about the output:
#
#  * The cell is cropped to the ink of the glyphs rather than to the font's ascent and
#    descent.  Sizing the cell to ascent + descent leaves about 40% of its height
#    blank, which makes the letters much smaller than the cell suggests.
#
#  * No comment may end with a backslash.  In C a trailing backslash is a line
#    continuation, so the comment for the backslash glyph swallowed the following
#    row and every glyph after it was shifted up by one.  Labels are checked below.
#
# Usage:
#   python3 tools/make_font.py [target ink height in pixels, default 13]
#
# Needs Pillow (pip install pillow).
import os
import sys
import urllib.request

from PIL import Image, ImageDraw, ImageFont

FONT_URL = ('https://github.com/google/fonts/raw/main/ofl/notosansmono/'
            'NotoSansMono%5Bwdth,wght%5D.ttf')
FONT_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'NotoSansMono.ttf')
OUT_FILE = 'font_aa.h'
TARGET_INK = int(sys.argv[1]) if len(sys.argv) > 1 else 13


def ensure_font():
    if not os.path.exists(FONT_FILE):
        print('downloading Noto Sans Mono (OFL 1.1) ...')
        urllib.request.urlretrieve(FONT_URL, FONT_FILE)
    return FONT_FILE


def render(font, ascent, ch, pad=64):
    img = Image.new('L', (pad * 2, pad * 2), 0)
    ImageDraw.Draw(img).text((pad, pad + ascent), ch, font=font, fill=255, anchor='ls')
    return img


def ink_box(font, ascent, codes):
    left, top, right, bottom = 10 ** 6, 10 ** 6, -1, -1
    for code in codes:
        box = render(font, ascent, chr(code)).getbbox()
        if not box:
            continue
        left = min(left, box[0]); top = min(top, box[1])
        right = max(right, box[2]); bottom = max(bottom, box[3])
    return left, top, right, bottom


font_path = ensure_font()
codes = list(range(32, 127))

best = None
for size in range(8, 40):
    f = ImageFont.truetype(font_path, size)
    ascent, _ = f.getmetrics()
    box = ink_box(f, ascent, [ord('H')])
    h = box[3] - box[1]
    if best is None or abs(h - TARGET_INK) < abs(best[1] - TARGET_INK):
        best = (size, h, ascent, f)
size, cap_h, ascent, font = best

bx0, by0, bx1, by1 = ink_box(font, ascent, codes)
cell_w, cell_h = bx1 - bx0, by1 - by0

SPECIAL = {32: 'space', 39: 'apostrophe', 92: 'backslash'}

header = [
    '// SPDX-License-Identifier: Apache-2.0',
    '// Copyright 2026 tony1tf',
    '//',
    '// Anti-aliased monospaced text font, ASCII 32..126.  One byte of ink per pixel:',
    '// 0 = background, 255 = full ink.  The display driver blends it between the',
    '// foreground and background colours, which is what keeps the edges smooth.',
    '//',
    '// Rasterised from Noto Sans Mono at %d px by tools/make_font.py, cropped to the' % size,
    '// glyph ink (%d x %d) so the letters fill the cell.  Noto Sans Mono is licensed' % (cell_w, cell_h),
    '// under the SIL Open Font License 1.1; see OFL.txt.  No font file is distributed',
    '// with this sketch, only the pixel coverage of the glyphs.',
    '#ifndef FONT_AA_H',
    '#define FONT_AA_H',
    '#include <stdint.h>',
    '',
    '#define FONT_CELL_W %d' % cell_w,
    '#define FONT_CELL_H %d' % cell_h,
    '#define FONT_FIRST 32',
    '#define FONT_LAST 126',
    '',
    'static const uint8_t FONT_AA[95][FONT_CELL_H * FONT_CELL_W] = {',
]
body = []
for code in codes:
    glyph = render(font, ascent, chr(code)).crop((bx0, by0, bx1, by1))
    label = SPECIAL.get(code, chr(code))
    if label.endswith(chr(92)):
        label = 'backslash'
    row = ', '.join('0x%02X' % v for v in glyph.getdata())
    body.append('  { %s },  // %s' % (row, label))

footer = ['};', '', '#endif', '']

text = chr(10).join(header + body + footer)

# Validate the output before it replaces the real file.  A damaged header is hard to
# spot and stops the sketch compiling in a confusing place, so refuse to write one.
lines = text.split(chr(10))
rows = [l for l in lines if l.strip().startswith('{')]
# Each row has one comma per byte (the byte separators plus the one after the brace).
# Only count up to the comment: the label for the comma character is itself a comma.
bad_rows = [l for l in rows if l.split('//')[0].count(',') != cell_h * cell_w]
backslash = [i + 1 for i, l in enumerate(lines) if l.rstrip().endswith(chr(92))]
if len(rows) != 95 or bad_rows or backslash:
    print('not written: %d rows, %d malformed, comments ending in backslash at %s'
          % (len(rows), len(bad_rows), backslash[:5]))
    raise SystemExit(1)

# Replace the file in one step, so an interrupted run cannot leave half a header.
tmp = OUT_FILE + '.tmp'
with open(tmp, 'w') as fh:
    fh.write(text)
os.replace(tmp, OUT_FILE)

print('wrote %s: 95 glyphs of %d x %d (Noto size %d, cap height %d)'
      % (OUT_FILE, cell_w, cell_h, size, cap_h))

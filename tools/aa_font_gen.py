#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_font_gen.h: the game's font, one bit a pixel.

    python3 tools/aa_font_gen.py

A glyph is 0x80 bytes read from /data.bin each time the original draws it
(sub_020209F8; notes: docs\\text.md):

  * English, glyph < 0x100: base 0x01BFC374;
  * any language, glyph >= 0x100: base 0x01BCB374, the Japanese font,
    indexed by the same glyph number.

The layout is four 4-bit 8x8 tiles, two across. The row-order table at
0x020B3C88 lists, for each of 16 rows, the eight source bytes -- four
from the left tile, four from the right -- and the **low nibble is the
left pixel**. So a glyph is 16x16.

**The font is one bit in practice**, and this generator proves it rather
than trusting it: every nibble of every glyph it emits is 0 or 3, and it
fails if one is not. That is what lets 0x80 bytes a glyph become 32, and
it is the saving notes\\size-budget.md counts.

Emitted as 16 rows of two bytes, the **most significant bit leftmost**,
which is the order a drawing loop shifts out of.

Which glyphs: 0x110 of them, matching the advance table's length
(tools/aa_text_gen.py), plus the one kanji cases 1-4 use, 0x279 -- put
last, since a 634-entry array for one glyph would be most of a kilobyte
of nothing. AA_FONT_KANJI maps it.

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_font_gen.h')

GLYPH = 0x80                    # bytes a glyph occupies in /data.bin
GLYPHS = 0x110                  # as many as the advance table covers
KANJI = 0x279                   # the one above 0x110 cases 1-4 use
INK = 3                         # the only non-zero colour number in the font


class FontError(Exception):
    pass


def rows_table(rom):
    """The 16 x 8 row-order table: for each row, the eight source bytes."""
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)['FONT_ROWS'] - base
    return arm9[at:at + 16 * 8]


def glyph_rows(data, order, english_at, japanese_at, n):
    """-> [16 rows of 16 colour numbers] for glyph n."""
    at = (english_at if n < 0x100 else japanese_at) + n * GLYPH
    raw = data[at:at + GLYPH]
    if len(raw) != GLYPH:
        raise FontError(f'glyph {n:#x} runs past /data.bin')
    out = []
    for r in range(16):
        px = []
        for k in range(8):
            b = raw[order[r * 8 + k]]
            px.append(b & 0x0F)             # low nibble is the left pixel
            px.append(b >> 4)
        out.append(px)
    return out


def pack(rows, n):
    """16 rows of 16 pixels -> 32 bytes, one bit a pixel, MSB leftmost."""
    out = []
    for row in rows:
        for half in (row[:8], row[8:]):
            b = 0
            for i, p in enumerate(half):
                if p == 0:
                    continue
                if p != INK:
                    raise FontError(
                        f'glyph {n:#x} has colour number {p}, not 0 or {INK}: '
                        f'the font is not one bit after all, and the port\'s '
                        f'32 bytes a glyph do not hold it')
                b |= 0x80 >> i
            out.append(b)
    return out


def font(rom):
    data = rom.file('/data.bin')
    order = rows_table(rom)
    at = facts(rom)
    english, japanese = at['FONT_ENGLISH'], at['FONT_JAPANESE']
    glyphs = [pack(glyph_rows(data, order, english, japanese, n), n)
              for n in range(GLYPHS)]
    glyphs.append(pack(glyph_rows(data, order, english, japanese, KANJI), KANJI))
    ink = sum(bin(b).count('1') for g in glyphs for b in g)
    return glyphs, ink


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        glyphs, ink = font(Rom.open())
    except (RomError, FontError) as e:
        print(f'aa_font_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_font_gen.py.',
        '',
        '#ifndef __AA_FONT_GEN_H__',
        '#define __AA_FONT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// 16 x 16, one bit a pixel, 16 rows of two bytes, MSB leftmost.',
        f'#define AA_FONT_GLYPHS {len(glyphs)}',
        f'#define AA_FONT_KANJI  {KANJI:#05x}   '
        f'// drawn from entry {len(glyphs) - 1}',
        '#define AA_FONT_W      16',
        '#define AA_FONT_H      16',
        '',
        '// Defined once, in platform/lp_text.c (AA_FONT_GEN_DEFINE): as a',
        '// static table the text and the strip each carried a copy, 8.7 KB.',
        f'extern const uint8_t aa_font_bits[{len(glyphs)}][32];',
        '',
        '#ifdef AA_FONT_GEN_DEFINE',
        f'const uint8_t aa_font_bits[{len(glyphs)}][32] = {{',
    ]
    for n, g in enumerate(glyphs):
        who = f'{KANJI:#05x}' if n == len(glyphs) - 1 else f'{n:#05x}'
        lines.append('\t{ ' + ', '.join('0x%02X' % b for b in g) +
                     ' },  // ' + who)
    lines += ['};', '#endif', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(glyphs)} glyphs, {len(glyphs) * 32} bytes, '
          f'{ink} ink pixels')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

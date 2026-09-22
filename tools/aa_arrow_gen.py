#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_arrow_gen.h: the advance arrow.

    python3 tools/aa_arrow_gen.py

The little triangle that says "press A", which `sub_02023A08` puts up
every frame the script is waiting for the player.

## Finding it, because the obvious way did not

`sub_02023A08` writes OAM entry 54 of the top screen's shadow with tile
**`0x73`**, and nothing in the constant transfer sites lands on
`0x73 * 32 = 0xE60`.  The tiles are not 32 bytes apart: `state3_sub0`
writes `DISPCNT = 0x40211F10`, whose bits 20-21 are **2**, and on the DS
that is a **128-byte** OBJ boundary.  `0x73 * 128 = 0x3980`, which is one
of the destinations -- from `sub_020239B4`, which the scene's own text
set-up calls.

    /data.bin 0x01A9A5F4, 128 bytes -> 0x3980, slot 0x0F

128 bytes at 4bpp is a 16 x 16 sprite, and the OAM word's `0x4000` in
attribute 1 is the size bit that says so.  The DS lays a 16 x 16 OBJ out
as four 8 x 8 tiles in 1D order.

## It costs the palette nothing

Every pixel of it is colour **3** or transparent -- the same single ink
the font uses (`tools/aa_font_gen.py`), because it is drawn by the same
part of the game.  So it is carried as a **1bpp mask**, 16 rows of two
bytes, and drawn in the text layer's own ink.  32 bytes in the cartridge
instead of 128, and no palette entry at all.

This generator **checks** that rather than assuming it: a pixel that is
neither 0 nor 3 fails the build.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_arrow_gen.h')

TILES = 0x01A9A5F4              # /data.bin, the site at 0x020239D4
BYTES = 128
SIZE = 16                       # 16 x 16, from the OAM size bit
INK = 3                         # the only colour it uses, and the font's


def arrow_mask(data):
    """-> 16 rows of a 16-bit mask, most significant bit leftmost."""
    tl = data[TILES:TILES + BYTES]
    if len(tl) != BYTES:
        raise RomError('the arrow runs off the end of /data.bin')
    px = [[0] * SIZE for _ in range(SIZE)]
    for t in range(4):                      # 1D order: across, then down
        tx, ty = (t % 2) * 8, (t // 2) * 8
        tile = tl[t * 32:(t + 1) * 32]
        for row in range(8):
            for b, byte in enumerate(tile[row * 4:row * 4 + 4]):
                for half in range(2):
                    v = (byte >> (4 * half)) & 15
                    if v not in (0, INK):
                        raise RomError(
                            f'the arrow uses colour {v}, not just {INK}: '
                            f'it cannot be carried as a mask')
                    px[ty + row][tx + b * 2 + half] = v
    rows = []
    for row in px:
        w = 0
        for col, v in enumerate(row):
            if v:
                w |= 0x8000 >> col
        rows.append(w)
    return rows


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rows = arrow_mask(Rom.open().file('/data.bin'))
    except RomError as e:
        print(f'aa_arrow_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_arrow_gen.py.',
        '',
        '#ifndef __AA_ARROW_GEN_H__',
        '#define __AA_ARROW_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_ARROW_SIZE {SIZE}',
        '// The ink it is drawn in: colour 3 of the text layer, which is',
        '// the font\'s own, so the arrow costs the palette nothing.',
        f'#define AA_ARROW_INK  {INK}',
        '',
        '// One bit a pixel, most significant bit leftmost -- the same',
        '// shape aa_font_gen.h uses, and for the same reason.',
        f'static const uint16_t aa_arrow_bits[{SIZE}] = {{',
    ]
    for w in rows:
        lines.append(f'\t0x{w:04X},')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    wide = max((w.bit_length() for w in rows), default=0)
    print(f'aa_arrow_gen: {SIZE}x{SIZE}, {sum(bin(w).count("1") for w in rows)} '
          f'pixels set, {SIZE - wide + 1} columns wide -> '
          f'{os.path.relpath(OUT, REPO)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

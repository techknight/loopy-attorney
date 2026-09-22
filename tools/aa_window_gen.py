#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_window_gen.h: the text window's box.

    python3 tools/aa_window_gen.py

The dialogue box is a **nine-patch of 8x8 tiles**, and the original draws
it by writing one byte a cell into the script context's tilemap
(`sub_0201AA98`, from the table `WINDOW_MAP_EN`; `notes\\docs\\text.md`):

    row 16   02 08 08 ... 08 03      corners and the top edge
    rows 17-22  06 01 01 ... 01 07   sides and the body
    row 23   04 09 09 ... 09 05      corners and the bottom edge

-- so rows 16 to 23 of a 32-cell row, which is **y = 128..191, the whole
width of the screen**. (The Japanese box starts two rows lower and is six
rows tall; the English one is what this port draws.)

The tiles themselves are the second of `state3_sub0`'s four fixed
transfers, `/data.bin 0x01A807D4 -> 0, 0x1000 bytes, slot 0x12`, and the
box uses only the first ten of the 128 -- and, measured here, only **four
colours**: 0 (transparent), 1, 2 and 3. That matters more than it looks:
the Loopy has one 256-entry palette and every entry is spoken for
(`notes\\docs\\render.md`), and three colours fit in the text layer's own
bank with room to spare, so the window costs the port **nothing**.

So this emits the ten tiles already expanded to one byte a pixel, with
the port's palette indices baked in (colour c becomes INK_BASE + c, and 0
stays 0 = transparent), the map rows as they are in the ARM9, and the
three colours in the Loopy's own order.

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                   # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_window_gen.h')

TILES = 0x01A807D4              # /data.bin: state3_sub0's second transfer
PALETTE = 0x01A807B4            # opcode 1C mode 0's transfer, 0x20 bytes
ROW0 = 16                       # the first tilemap row the box covers
ROWS = 8
COLS = 32
NTILES = 10                     # the box uses tiles 0..9
# Where the box's three colours go in the Loopy's palette. The text layer's
# bank is 0..15 and the font's ink lands on 3, 6, 9 and 12 (docs\text.md),
# so 13..15 are free and the window needs no bank of its own.
INK_BASE = 12


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        data = rom.file('/data.bin')
        arm9, base = rom.arm9(), rom.arm9_base
        at = facts(rom)['WINDOW_MAP_EN'] - base
    except RomError as e:
        print(f'aa_window_gen: {e}', file=sys.stderr)
        return 1

    rows = [arm9[at + 32 * r:at + 32 * (r + 1)] for r in range(ROWS)]
    used = set()
    for r in rows:
        used |= set(r)
    if max(used) >= NTILES:
        print(f'aa_window_gen: the box uses tile {max(used)}, past the '
              f'{NTILES} this emits', file=sys.stderr)
        return 1

    # The tiles, 4bpp 8x8 in the hardware's order, expanded to a byte a
    # pixel with the port's indices in them.
    tiles = []
    colours = set()
    for t in range(NTILES):
        raw = data[TILES + t * 0x20:TILES + (t + 1) * 0x20]
        px = bytearray(64)
        for y in range(8):
            for b in range(4):
                v = raw[y * 4 + b]
                for half in range(2):
                    c = (v >> (4 * half)) & 15
                    colours.add(c)
                    px[y * 8 + b * 2 + half] = 0 if c == 0 else INK_BASE + c
        tiles.append(bytes(px))
    if max(colours) + INK_BASE > 15:
        print(f'aa_window_gen: the box uses colour {max(colours)}, which '
              f'does not fit the text layer\'s bank at {INK_BASE}',
              file=sys.stderr)
        return 1

    pal = data[PALETTE:PALETTE + 0x20]
    loopy = []
    for c in sorted(colours - {0}):
        w = struct.unpack_from('<H', pal, 2 * c)[0]
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        loopy.append((INK_BASE + c, (r << 10) | (g << 5) | b))

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_window_gen.py.',
        '',
        '#ifndef __AA_WINDOW_GEN_H__',
        '#define __AA_WINDOW_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_WINDOW_ROW0    {ROW0}      // the first tilemap row',
        f'#define AA_WINDOW_ROWS    {ROWS}',
        f'#define AA_WINDOW_COLS    {COLS}',
        f'#define AA_WINDOW_TILES   {NTILES}',
        f'#define AA_WINDOW_INK     {INK_BASE}  // colour c is at INK + c',
        f'#define AA_WINDOW_COLOURS {len(loopy)}',
        '',
        '// One byte a cell, as sub_0201AA98 writes them.',
        f'static const uint8_t aa_window_map[{ROWS}][{COLS}] = {{',
    ]
    for r in rows:
        lines.append('\t{ ' + ' '.join(f'0x{v:02X},' for v in r) + ' },')
    lines += ['};', '',
              '// Ten 8x8 tiles, a byte a pixel, 0 transparent.',
              f'static const uint8_t aa_window_tile[{NTILES}][64] = {{']
    for px in tiles:
        lines.append('\t{')
        for y in range(8):
            lines.append('\t\t' + ' '.join(f'{v}u,' for v in px[y * 8:y * 8 + 8]))
        lines.append('\t},')
    lines += ['};', '',
              '// (palette entry, the Loopy\'s RGB555) for each colour used.',
              'static const struct { uint8_t at; uint16_t rgb; }',
              f'\taa_window_colour[{len(loopy)}] = {{']
    for entry, rgb in loopy:
        lines.append(f'\t{{ {entry}u, 0x{rgb:04X}u }},')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: rows {ROW0}..{ROW0 + ROWS - 1}, tiles {sorted(used)}, '
          f'colours {sorted(colours)} -> palette entries '
          f'{[e for e, _ in loopy]}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

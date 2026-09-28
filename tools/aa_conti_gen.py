#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_conti_gen.h: the Continue screen's "LOAD" panel.

    python3 tools/aa_conti_gen.py

The title's Continue (touch state 01 mode 4) shows the save's details
on a panel of its own: texture `conti2` (piece 0x61 of the table at
0x020B990C, its name at 0x020B7094), drawn by mode 4's frame routine
0x0204A86C through sub_02040ED0 flat at (x, 0), 256 x 128 -- loaded by
sub_02042FE8 from /data.bin 0x0257B4CC in English (0x0204A3A0), 0x4034
bytes: a format-3 container, 4 bits a pixel, one sixteen-colour
palette. The picture is a dark red rounded box with a bevelled border
and "LOAD" in green letters; everything round it is colour 0, the green
key. The port carries the box alone -- BOX_X..BOX_X + BOX_W - 1 by
BOX_Y..BOX_Y + BOX_H - 1 of the texture, checked here to hold every
pixel that is not colour 0 -- unpacked, since it is drawn straight from
the cartridge (the RAM has no room to unpack it into).

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
from aa_census import container             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_conti_gen.h')

CONTI2 = 0x0257B4CC             # /data.bin, English (0x0204A3A0)
CONTI2_LEN = 0x4034
BOX_X, BOX_Y, BOX_W, BOX_H = 29, 5, 198, 86


def box(data):
    blob = data[CONTI2:CONTI2 + CONTI2_LEN]
    if len(blob) != CONTI2_LEN:
        raise RomError('conti2 runs off the end of /data.bin')
    fmt, w, h, bits, texels, pals = container(blob)
    if (w, h, bits) != (256, 128, 4):
        raise RomError(f'conti2 is {w} x {h} at {bits} bits, not 256 x 128 at 4')

    def px(x, y):
        b = texels[y * (w // 2) + x // 2]
        return (b >> 4) if x & 1 else (b & 15)

    for y in range(h):
        for x in range(w):
            inside = BOX_X <= x < BOX_X + BOX_W and BOX_Y <= y < BOX_Y + BOX_H
            if px(x, y) and not inside:
                raise RomError(f'conti2 has a pixel at ({x}, {y}) outside the box')
    out = bytearray()
    used = set()
    for y in range(BOX_Y, BOX_Y + BOX_H):
        for x in range(BOX_X, BOX_X + BOX_W, 2):
            lo, hi = px(x, y), px(x + 1, y)
            used |= {lo, hi}
            out.append(lo | hi << 4)
    pal = []
    for c in range(16):
        v = struct.unpack_from('<H', pals, 2 * c)[0]
        r, g, b = v & 31, (v >> 5) & 31, (v >> 10) & 31
        pal.append((r << 10) | (g << 5) | b)
    return bytes(out), pal, sorted(used - {0})


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        pixels, pal, used = box(Rom.open().file('/data.bin'))
    except RomError as e:
        print(f'aa_conti_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_conti_gen.py.',
        '',
        '#ifndef __AA_CONTI_GEN_H__',
        '#define __AA_CONTI_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// The Continue panel: the box of conti2, at its place in the',
        '// texture (the texture is drawn at (x, 0) on the DS).',
        f'#define AA_CONTI_X {BOX_X}',
        f'#define AA_CONTI_Y {BOX_Y}',
        f'#define AA_CONTI_W {BOX_W}',
        f'#define AA_CONTI_H {BOX_H}',
        '',
        '// 4 bits a pixel, low nibble left, 0 transparent.',
        f'static const uint8_t aa_conti_pixels[{len(pixels)}] = {{',
    ]
    for i in range(0, len(pixels), 24):
        lines.append('\t' + ''.join(f'0x{b:02X},' for b in pixels[i:i + 24]))
    lines += ['};', '',
              f'// Its sixteen colours in the Loopy\'s order; used: {used}.',
              'static const uint16_t aa_conti_palette[16] = {',
              '\t' + ' '.join(f'0x{v:04X}u,' for v in pal),
              '};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'wrote {OUT}: {len(pixels)} bytes, colours {used}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

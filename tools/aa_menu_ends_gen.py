#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_menu_ends_gen.h: the Move and Talk plates' ends.

    python3 tools/aa_menu_ends_gen.py

On the DS a Move or Talk entry is **three quads**, not one: the 128 x 32
label between two ends cut from `sai_15`, drawn by the screens' own
loops through `sub_020420C8` (Move 0x02057F98, piece table 0x020BC804;
Talk 0x020568E4, table 0x020BC774 -- three 12-byte records a slot,
`{texture record, dx, ...}`). The texture records (0x020B990C, 0x14
bytes each: name, u, v, w, h) put both ends in `sai_15`:

    left end   records 0x65 (Move), 0x6B (Talk)   u 0,  w 16, h 32
    right end  records 0x66 (Move), 0x6C (Talk)   u 16, w 16, h 32

`sai_15` is a format-3 container at /data.bin 0x02568CF0 (0x494
bytes, load-list entries 0x020B65A4 and 0x020B69C4): 64 x 32 at 4 bits
and four palettes. Of each 16-wide quad only one half has pixels --
the left end's columns 8-15, the right end's 16-23 -- so the port
carries those two 8 x 32 halves and places them where they show.

**They cost the palette nothing**: they use indices 1, 2, 3 and 9 only,
which are the labels' own colours in the labels' palette 0 (plain) and
1 (gold, the pressed plate), so they are drawn in the labels' bank.
This generator checks the indices rather than assuming them.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
from aa_census import container             # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_menu_ends_gen.h')

SAI_15 = 0x02568CF0             # /data.bin
SAI_15_LEN = 0x494
LEFT_U = 8                      # the left end's pixels: columns 8-15
RIGHT_U = 16                    # the right end's: columns 16-23
END_W = 8
END_H = 32
USED = {0, 1, 2, 3, 9}


def ends(data):
    blob = data[SAI_15:SAI_15 + SAI_15_LEN]
    if len(blob) != SAI_15_LEN:
        raise RomError('sai_15 runs off the end of /data.bin')
    fmt, w, h, bits, texels, _pals = container(blob)
    if (w, h, bits) != (64, 32, 4):
        raise RomError(f'sai_15 is {w} x {h} at {bits} bits, not 64 x 32 at 4')
    row_bytes = w // 2

    def px(x, y):
        b = texels[y * row_bytes + x // 2]
        return (b >> 4) if x & 1 else (b & 15)

    out = []
    for u0 in (LEFT_U, RIGHT_U):
        piece = bytearray()
        for y in range(END_H):
            for x in range(u0, u0 + END_W, 2):
                lo, hi = px(x, y), px(x + 1, y)
                for v in (lo, hi):
                    if v not in USED:
                        raise RomError(f'sai_15 uses colour {v} at ({x}, {y}): '
                                       'not one the labels share')
                piece.append(lo | hi << 4)
        # Nothing outside the half that is carried: the other half blank.
        base = 0 if u0 == LEFT_U else 16
        for y in range(END_H):
            for x in range(base, base + 16):
                if not (u0 <= x < u0 + END_W) and px(x, y):
                    raise RomError(f'sai_15 has a pixel at ({x}, {y}) outside '
                                   f'the carried half of its quad')
        out.append(bytes(piece))
    return out


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        left, right = ends(Rom.open().file('/data.bin'))
    except RomError as e:
        print(f'aa_menu_ends_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_menu_ends_gen.py.',
        '',
        '#ifndef __AA_MENU_ENDS_GEN_H__',
        '#define __AA_MENU_ENDS_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_MENU_END_W {END_W}',
        f'#define AA_MENU_END_H {END_H}',
        '',
        '// 4 bits a pixel, low nibble left, in the labels\' bank.',
    ]
    for name, piece in (('left', left), ('right', right)):
        lines.append(f'static const uint8_t aa_menu_end_{name}'
                     f'[{END_W * END_H // 2}] = {{')
        for i in range(0, len(piece), 16):
            lines.append('\t' + ', '.join(f'0x{b:02X}' for b in piece[i:i + 16]) + ',')
        lines.append('};')
    lines += ['', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'wrote {OUT}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_xexam_gen.h: the trial's evidence-examine hotspots.

    python3 tools/aa_xexam_gen.py [--check]

Opcode 3E leaves a row number in the interface block's byte 9 and 3F
asks the touch screen for the examine (request 0x1D, touch state 0E).
When the player checks a spot, the screen's mode 5 (0x0204EF00) takes
row `byte 9` of the table at XEXAM_TABLE -- 0x2C bytes: two
quadrilaterals of four (x, y) points, then three 16-bit messages: the
first quad's, the second's, and the miss's -- and tests the cursor's
16 x 16 box against each quad with sub_02022748 (src/aa_spot.c,
AaSpot_BoxIn). Thirteen rows are real; cases 1-4's scripts name 0-6.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_xexam_gen.h')
ROW = 0x2C


def rows(rom):
    f = facts(rom)
    data, base = rom.arm9(), rom.arm9_base
    at = f['XEXAM_TABLE'] - base
    out = []
    for n in range(f['XEXAM_ROWS']):
        b = data[at + n * ROW:at + (n + 1) * ROW]
        if len(b) != ROW:
            raise RomError('the examine table runs off the ARM9')
        v = struct.unpack('<16h3H', b[:38])
        out.append((v[0:8], v[8:16], v[16], v[17], v[18]))
    return out


def check(table):
    for n, (qa, qb, hit_a, hit_b, miss) in enumerate(table):
        for m in (hit_a, hit_b, miss):
            if m < 0x80 or m >= 0x200:
                raise RomError(f'row {n}: message {m:#x} is not one')
        for q in (qa, qb):
            if any(c < 0 or c > 0x1FF for c in q):
                raise RomError(f'row {n}: a point is off any picture')


def main(argv):
    if argv and argv != ['--check']:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        table = rows(rom)
        check(table)
    except RomError as e:
        print(f'aa_xexam_gen: {e}', file=sys.stderr)
        return 1
    if argv == ['--check']:
        print(f'aa_xexam_gen: {len(table)} rows')
        return 0
    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_xexam_gen.py.',
        '',
        '#ifndef __AA_XEXAM_GEN_H__',
        '#define __AA_XEXAM_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_XEXAM_ROWS {len(table)}',
        '',
        '// One row of the evidence-examine table (0x020AAD9C): two',
        '// quadrilaterals as x[4], y[4] each, the message each earns, the',
        '// miss\'s.',
        'typedef struct AaXexamRow {',
        '\tint16_t ax[4], ay[4], bx[4], by[4];',
        '\tuint16_t hit_a, hit_b, miss;',
        '} AaXexamRow;',
        '',
        f'static const AaXexamRow aa_xexam_rows[{len(table)}] = {{',
    ]
    for qa, qb, hit_a, hit_b, miss in table:
        ax = ', '.join(str(qa[i]) for i in (0, 2, 4, 6))
        ay = ', '.join(str(qa[i]) for i in (1, 3, 5, 7))
        bx = ', '.join(str(qb[i]) for i in (0, 2, 4, 6))
        by = ', '.join(str(qb[i]) for i in (1, 3, 5, 7))
        lines.append(f'\t{{ {{{ax}}}, {{{ay}}}, {{{bx}}}, {{{by}}}, {hit_a}u, {hit_b}u, {miss}u }},')
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(table)} rows')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

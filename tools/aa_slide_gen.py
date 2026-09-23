#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_slide_gen.h: the character slide's speed profiles.

    python3 tools/aa_slide_gen.py

Opcode 1A slides the character on or off over 0x1F frames (notes:
script_vm.md).  Each of the six routines of table 0x020B4564 moves the
character's x by a byte of one of three tables, indexed by the slide's
counter; every odd entry is zero, so the character moves on even frames.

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

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_slide_gen.h')
# SLIDE_TABLES (tools/aa_facts.py) is the first of the three, the
# literals of tbl_020B4564_sub0, _sub2 and _sub1 in that order; they lie
# one after another, 0x20 bytes each.
STEPS = 0x20


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_slide_gen: {e}', file=sys.stderr)
        return 1
    arm9, base = rom.arm9(), rom.arm9_base
    rows = []
    first = facts(rom)['SLIDE_TABLES']
    for at in (first, first + STEPS, first + 2 * STEPS):
        raw = arm9[at - base:at - base + STEPS]
        rows.append([b - 256 if b > 127 else b for b in raw])
    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_slide_gen.py.',
        '',
        '#ifndef __AA_SLIDE_GEN_H__',
        '#define __AA_SLIDE_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_SLIDE_STEPS {STEPS}',
        f'#define AA_SLIDE_PROFILES {len(rows)}',
        '',
        '// By profile, then by the slide\'s counter: pixels to move this frame.',
        f'static const int8_t aa_slide_step[{len(rows)}][{STEPS}] = {{',
    ]
    for row in rows:
        lines.append('\t{ ' + ' '.join(f'{v},' for v in row) + ' },')
    cols = facts(rom)['SLIDE_COLUMNS']
    lines += ['};', '',
              '// The courtroom strip\'s column course under a slide (sub_0201F110):',
              '// by the slide\'s counter / 2, table A for kinds 0-1 (up from 0) and',
              '// 4-5 (0x82 down), table B for kinds 2-3 (0x82 down).',
              'static const uint8_t aa_slide_column[2][16] = {']
    for at in cols:
        vals = struct.unpack_from('<16H', arm9, at - base)
        if any(v > 0x82 for v in vals):
            raise RomError(f'a slide column at {at:#x} is past the course')
        lines.append('\t{ ' + ', '.join(str(v) for v in vals) + ' },')
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(rows)} profiles of {STEPS} steps '
          f'({", ".join(str(sum(r)) for r in rows)} pixels)')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

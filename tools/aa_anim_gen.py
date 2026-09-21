#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_anim_gen.h: the animation slot and record tables.

    python3 tools/aa_anim_gen.py

The script names a character's animations by slot; the ARM9's slot table
(tools/aa_census.py, SLOT_TABLE) gives each slot's pair of blobs and the
offset of the animation inside the pair's animation blob.  Objects other
than the character are made by animation ID through the record table
(ANIM_TABLE): a slot, a position and flags; the English variant is taken
where a record names one, as the game does when its language is English.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_anim                              # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_anim_gen.h')


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        table = aa_anim.slots(rom)
        recs = aa_anim.records(rom)
    except RomError as e:
        print(f'aa_anim_gen: {e}', file=sys.stderr)
        return 1
    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_anim_gen.py.',
        '',
        '#ifndef __AA_ANIM_GEN_H__',
        '#define __AA_ANIM_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_ANIM_SLOTS {len(table)}',
        '',
        '// { pair, offset of the animation in the pair\'s animation blob }',
        f'static const uint16_t aa_anim_slot[{len(table)}][2] = {{',
    ]
    for i in range(0, len(table), 8):
        lines.append('\t' + ' '.join(f'{{{p}, {o}}},' for p, o in table[i:i + 8]))
    lines += [
        '};',
        '',
        f'#define AA_ANIM_RECORDS {len(recs)}',
        '',
        'typedef struct AaAnimRecord {',
        '\tuint16_t slot;',
        '\tint16_t x, y;',
        '\tuint32_t flags;',
        '\tuint8_t prio;',
        '} AaAnimRecord;',
        '',
        '// By animation ID.',
        f'static const AaAnimRecord aa_anim_record[{len(recs)}] = {{',
    ]
    for i in range(0, len(recs), 4):
        lines.append('\t' + ' '.join(f'{{{s}, {x}, {y}, 0x{f:08X}u, {p}}},'
                                      for s, x, y, f, p in recs[i:i + 4]))
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(table)} slots, {len(recs)} records')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

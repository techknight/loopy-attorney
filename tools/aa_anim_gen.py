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
import aa_census                            # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_anim_gen.h')


END_CODE = {'loop': 0, 'stop': 1, 'remove': 2}


def slot_ends(rom, table):
    """How each slot's animation ends: 0 loops, 1 stops, 2 removes the
    object (the frame record's terminator byte, 0xFF / 0xFE / 0xFD). The
    host's walker has no animation data and stands every animation in
    with one that stops; the thirteen that remove themselves -- the
    shouts among them -- it removes by this table."""
    arc = aa_anim.Archive(rom.file('/data.bin'), aa_census.PAIR_ARCHIVE)
    ends = []
    for pair, header in table:
        if 2 * pair + 1 >= len(arc):
            ends.append(0)
            continue
        try:
            _fr, how = aa_anim.frames(arc.entry(2 * pair + 1), header)
        except aa_anim.AnimError:
            ends.append(0)
            continue
        ends.append(END_CODE.get(how, 0))
    return ends


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        table = aa_anim.slots(rom)
        recs = aa_anim.records(rom)
        ends = slot_ends(rom, table)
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
        '\tuint8_t hw;',
        '} AaAnimRecord;',
        '',
        '// By animation ID.',
        f'static const AaAnimRecord aa_anim_record[{len(recs)}] = {{',
    ]
    for i in range(0, len(recs), 4):
        lines.append('\t' + ' '.join(f'{{{s}, {x}, {y}, 0x{f:08X}u, {p}, {h}}},'
                                      for s, x, y, f, p, h in recs[i:i + 4]))
    lines += [
        '};',
        '',
        '// How each slot\'s animation ends: 0 loops, 1 stops, 2 removes the',
        '// object (the terminator byte 0xFF, 0xFE, 0xFD).',
        f'static const uint8_t aa_anim_slot_end[{len(ends)}] = {{',
    ]
    for i in range(0, len(ends), 32):
        lines.append('\t' + ' '.join(f'{e},' for e in ends[i:i + 32]))
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(table)} slots, {len(recs)} records')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

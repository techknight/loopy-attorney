#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_verdict_gen.h: the verdict's word, as numbers.

    python3 tools/aa_verdict_gen.py

Game state 9 spells "Guilty" or "NotGuilty" a letter at a time from the
tables at 0x020B45B0 (six records) and 0x020B4640 (nine), chosen by the
byte at globals + 0x0B.  A record is 0x18 bytes:

    +0x00 delay   +0x04,+0x06 x, y at the start
    +0x08,+0x0A x, y at the end     +0x0C,+0x0E scale, start and end
    +0x10 the /data.bin source      +0x14 its length

**x and y are the same at both ends in every record of both tables**, so
only the scale moves -- 0x200 to 0x100, two to one in 8.8 -- and the
letters zoom rather than fly.  This asserts that rather than assuming
it: a record that moved as well would fail the build.

The **art** is not here.  It goes in the pack (tools/aa_pack_gen.py),
because only the platform draws it; what the core needs is the timing
and the geometry, which is this.  Same split as the game-over messages
in aa_over_gen.h.

The output is derived from the user's ROM: it goes under src/aa_gen/,
which is never committed, and carries the stamp the commit guard
refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_verdict_gen.h')
NAMES = (('guilty', 6), ('not_guilty', 9))      # VERDICT_TABLES in tools/aa_facts.py
STRIDE = 0x18


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        arm9, base = rom.arm9(), rom.arm9_base
    except RomError as e:
        print(f'aa_verdict_gen: {e}', file=sys.stderr)
        return 1

    words, pieces = [], {}
    for (name, n), at in zip(NAMES, facts(rom)['VERDICT_TABLES']):
        rows = []
        for i in range(n):
            o = at - base + STRIDE * i
            delay = struct.unpack_from('<I', arm9, o)[0]
            x0, y0, x1, y1 = struct.unpack_from('<4h', arm9, o + 4)
            s0, s1 = struct.unpack_from('<2h', arm9, o + 0x0C)
            src, length = struct.unpack_from('<2I', arm9, o + 0x10)
            if (x0, y0) != (x1, y1):
                print(f'aa_verdict_gen: {name}[{i}] moves as well as '
                      f'scaling: ({x0},{y0}) -> ({x1},{y1})', file=sys.stderr)
                return 1
            pieces.setdefault((src, length), len(pieces))
            rows.append((delay, x0, y0, s0, s1, pieces[(src, length)]))
        words.append((name, rows))

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f"// {stamp} generated from the user's ROM by "
        f"tools/aa_verdict_gen.py.",
        '',
        '#ifndef __AA_VERDICT_GEN_H__',
        '#define __AA_VERDICT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        '// The verdict spells its word a letter at a time, each after its',
        '// own delay, each **zooming** from scale0 to scale1 over',
        '// AA_VERDICT_STEPS steps. x and y do not move -- the generator',
        '// refuses a table where they do. Ten: 0x0202D9A4 and 0x0202DD44',
        '// compare the step with 0xA, and 0x66666667 with asr #2 is a',
        '// divide by ten (read as five until 2026-10-25).',
        '#define AA_VERDICT_STEPS 10u',
        f'#define AA_VERDICT_PIECES {len(pieces)}',
        '',
        'typedef struct AaVerdictLetter {',
        '\tuint16_t delay;',
        '\tint16_t x, y;',
        '\tuint16_t scale0, scale1;        // 8.8',
        '\tuint8_t piece;                  // into the pack\'s letters',
        '} AaVerdictLetter;',
        '',
    ]
    for name, rows in words:
        lines.append(f'static const AaVerdictLetter '
                     f'aa_verdict_{name}[{len(rows)}] = {{')
        for delay, x, y, s0, s1, piece in rows:
            lines.append(f'\t{{ {delay}u, {x}, {y}, {s0}u, {s1}u, {piece}u }},')
        lines += ['};', '']
    lines += ['#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(pieces)} distinct letters, '
          + ', '.join(f'{n} {len(r)}' for n, r in words))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

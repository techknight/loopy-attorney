#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_over_gen.h: each part's game-over message.

    python3 tools/aa_over_gen.py

When the last penalty is spent, opcode 2B sends the script to a message
of the current section's own (op_2B at 0x020299B4 reads the table at
GAME_OVER_TABLE with the part number, globals + 0x69).  Cases 1-4 fill
the even entries.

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

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_over_gen.h')
# GAME_OVER_TABLE (tools/aa_facts.py) is op_2B's literal.
COUNT = 32                      # the part number is a byte; 0x1F is the last one used


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_over_gen: {e}', file=sys.stderr)
        return 1
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)['GAME_OVER_TABLE'] - base
    messages = [struct.unpack_from('<H', arm9, at + 2 * i)[0] for i in range(COUNT)]
    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_over_gen.py.',
        '',
        '#ifndef __AA_OVER_GEN_H__',
        '#define __AA_OVER_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_GAME_OVER_MESSAGES {COUNT}',
        '',
        '// By part number (globals + 0x69).',
        f'static const uint16_t aa_game_over_message[{COUNT}] = {{',
    ]
    for i in range(0, COUNT, 8):
        lines.append('\t' + ' '.join(f'{m},' for m in messages[i:i + 8]))
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {COUNT} parts')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

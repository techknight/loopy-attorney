#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_picture_gen.h: the picture records' flags.

    python3 tools/aa_picture_gen.py

The script asks for a background by picture ID; the ARM9's picture table
(tools/aa_gfx.py, PICTURE_TABLE) gives each picture's flags word, which
handlers read through sub_0201C82C: a non-zero low nibble is a picture
wider than the screen (opcode 1D scrolls it), bit 31 one of 16 colours.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_gfx                               # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_picture_gen.h')


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        flags = [rec[2] for rec in aa_gfx.picture_records(Rom.open())]
    except RomError as e:
        print(f'aa_picture_gen: {e}', file=sys.stderr)
        return 1
    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_picture_gen.py.',
        '',
        '#ifndef __AA_PICTURE_GEN_H__',
        '#define __AA_PICTURE_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_PICTURES {len(flags)}',
        '',
        '// By picture ID: the record\'s flags word (sub_0201C82C). Defined',
        '// once, in src/aa_picture.c: as a static table every file that',
        '// read it carried its own copy, nine of them.',
        f'extern const uint32_t aa_picture_flags[{len(flags)}];',
        '',
        '#ifdef AA_PICTURE_GEN_DEFINE',
        f'const uint32_t aa_picture_flags[{len(flags)}] = {{',
    ]
    for i in range(0, len(flags), 6):
        lines.append('\t' + ' '.join(f'0x{f:08X}u,' for f in flags[i:i + 6]))
    lines += ['};', '#endif', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(flags)} pictures')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

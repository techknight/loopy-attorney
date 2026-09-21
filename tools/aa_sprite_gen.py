#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_sprite_gen.h: the script's own sprites.

    python3 tools/aa_sprite_gen.py

Opcode 39 puts a sprite of its own on screen (notes: script_vm.md).  Each
ID has a 0x10-byte record: where its tiles lie in /data.bin, how many
bytes of them, the two OAM attribute words to start from, and the index
of an English replacement (9 = none), which sub_0202894C and
sub_020288F8 take when the language byte is 1 -- as it is here.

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

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_sprite_gen.h')
# SPRITE_TABLE and SPRITE_VARIANTS (tools/aa_facts.py) are
# sub_0202894C's two literals: 0x10 bytes an ID, and the English
# replacements, 8 bytes each.
NO_VARIANT = 9
COUNT = 0x20                    # cases 1-4 use IDs 0 to 0x1F


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_sprite_gen: {e}', file=sys.stderr)
        return 1
    arm9, base = rom.arm9(), rom.arm9_base
    table, variants = facts(rom)['SPRITE_TABLE'], facts(rom)['SPRITE_VARIANTS']
    rows = []
    for i in range(COUNT):
        at = table + 0x10 * i - base
        off, size, attr0, attr1, _unused, variant = struct.unpack_from('<IHHHHH', arm9, at)
        if variant != NO_VARIANT:
            vat = variants + 8 * variant - base
            off, size = struct.unpack_from('<IH', arm9, vat)
        rows.append((off, size, attr0, attr1))
    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_sprite_gen.py.',
        '',
        '#ifndef __AA_SPRITE_GEN_H__',
        '#define __AA_SPRITE_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_SPRITE_IDS {COUNT}',
        '',
        'typedef struct AaSpriteArt {',
        '\tuint32_t offset;        // in /data.bin, the English one where there is one',
        '\tuint16_t size;',
        '\tuint16_t attr0, attr1;  // the OAM words opcode 39 starts from',
        '} AaSpriteArt;',
        '',
        f'static const AaSpriteArt aa_sprite_art[{COUNT}] = {{',
    ]
    for off, size, a0, a1 in rows:
        lines.append(f'\t{{0x{off:08X}u, 0x{size:04X}u, 0x{a0:04X}u, 0x{a1:04X}u}},')
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {COUNT} sprite IDs')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

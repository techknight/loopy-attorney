#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_game_over_gen.h: the doors of the game over.

    python3 tools/aa_game_over_gen.py

Game state 2 (state_02, 0x02036410) is what follows a guilty verdict
when the last penalty is spent: opcode 24 hands over to it, and its
sub-state 0 loads a tile set and a palette onto BG2 and clears the
layer's map (src/aa_state.c). Sub-state 1 then closes two doors over
the screen, one tile column a frame from each side, from a map of 12
rows x 16 columns in the ARM9:

    map      0x020AFEFC, 12 rows x 16 bytes         (the ARM9)
    tiles    /data.bin 0x01A97AF4, 0x2E0 bytes      (slot 0x14 at 0x1000)
    palette  /data.bin 0x01AB0FB4, 16 colours       (slot 0x11 at 0x20)

Every map cell is written as `byte + 0x1080` on the left and
`byte + 0x1480` on the right: tile 0x80 on (where slot 0x14's 0x1000
lands, 0x1000 / 32), palette 1 (where slot 0x11's 0x20 lands), and bit
10, the horizontal flip, for the right-hand door. So the map's numbers
are the tile set's own, 0 .. 22 -- **all 23 are used and none is out of
range**, which is the check that the map and the tiles belong together.
The same twelve rows are written again 0x600 bytes on (psVar11[0x300]),
twelve map rows down: each door is the twelve rows twice.

The tiles are carried as the DS has them (4 bits a pixel, row-major,
low nibble left: the port's own order) and the palette in the Loopy's
colour format. The output is the game's data: it is written under
src/aa_gen/, which is never committed, and carries the stamp the commit
guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
from aa_facts import facts                  # noqa: E402
from aa_pack_util import loopy_words        # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_game_over_gen.h')

TILES_AT = 0x01A97AF4           # /data.bin; also in src/aa_state.c
TILES_LEN = 0x2E0
PAL_AT = 0x01AB0FB4
ROWS, COLS = 12, 16


def doors(rom):
    """-> (tiles, the map's 192 bytes, 16 Loopy colours)."""
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)['GAME_OVER_DOOR_MAP'] - base
    door_map = bytes(arm9[at:at + ROWS * COLS])
    tiles = bytes(data[TILES_AT:TILES_AT + TILES_LEN])
    have = len(tiles) // 32
    if len(tiles) != TILES_LEN or len(door_map) != ROWS * COLS:
        raise RomError('the door\'s tiles or map run off the end of their file')
    used = set(door_map)
    if max(used) >= have:
        raise RomError(f'the door map wants tile {max(used)} of {have}: '
                       'the map and the tiles do not match')
    if len(used) != have:
        raise RomError(f'the door map uses {len(used)} of {have} tiles; they '
                       'were expected to match exactly')
    cols = [(c & 31, (c >> 5) & 31, (c >> 10) & 31)
            for c in struct.unpack_from('<16H', data, PAL_AT)]
    pal = struct.unpack('>16H', loopy_words(cols))
    return tiles, door_map, pal


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        tiles, door_map, pal = doors(Rom.open())
    except RomError as e:
        print(f'aa_game_over_gen: {e}', file=sys.stderr)
        return 1

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_game_over_gen.py.',
        '',
        '#ifndef __AA_GAME_OVER_GEN_H__',
        '#define __AA_GAME_OVER_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_GAME_OVER_ROWS {ROWS}',
        f'#define AA_GAME_OVER_COLS {COLS}',
        f'#define AA_GAME_OVER_TILES {len(tiles) // 32}',
        '',
        '// Each tile 32 bytes, 4 bits a pixel, row-major, low nibble left.',
        f'static const uint8_t aa_game_over_tiles[{len(tiles)}] = {{',
    ]
    for i in range(0, len(tiles), 16):
        lines.append('\t' + ', '.join(f'0x{b:02X}' for b in tiles[i:i + 16]) + ',')
    lines += ['};', '',
              '// The left door\'s tile numbers, row by row; the right door is its',
              '// mirror.',
              f'static const uint8_t aa_game_over_map[{ROWS * COLS}] = {{']
    for r in range(ROWS):
        lines.append('\t' + ', '.join(f'0x{b:02X}' for b in door_map[r * COLS:(r + 1) * COLS]) + ',')
    lines += ['};', '',
              'static const uint16_t aa_game_over_pal[16] = {',
              '\t' + ', '.join(f'0x{w:04X}u' for w in pal[:8]) + ',',
              '\t' + ', '.join(f'0x{w:04X}u' for w in pal[8:]) + ',',
              '};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'wrote {OUT}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

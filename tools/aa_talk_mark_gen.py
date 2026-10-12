#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_talk_mark_gen.h: the Talk screen's check mark.

    python3 tools/aa_talk_mark_gen.py

The DS marks a topic already talked about with a red tick at the left
end of its plate (screenshots/ref-ds-q-talk-after1.png). The Talk
plates' draw (0x020568E4, the loop over the slots) tests, for each
slot, the topic's "talked" flag -- group 2, bit = the talk record's
byte 8 + slot, the bit opcode 0x0205600C's path sets when the topic is
chosen -- and when it is set calls

    sub_020442B4(0x6B, 2, slot y - 8, 7)    (0x02056990-0x020569C0)

which is sub_02044094(kind, x, y, palette): OBJ art kind 0x6B at x 2,
eight lines above the slot's y, in OBJ palette 7 -- which the Talk
screen itself loads as it opens, sub_02019878(0x01AB0F94, 0xE0, 0x20,
3) at 0x02055714: red, white and a pink edge (not the record's bank 7
from 0x02F51288, white and grey, which a first cut took).

The kind is laid as tools/aa_record_art.py lays every kind (the art
table at CURSOR_ART_TABLE, its shape and OBJ size). The port draws it in
the live palette's nearest colours, as the interface sprites are drawn,
so it costs the palette nothing.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
import aa_record_art                        # noqa: E402
import struct                               # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_talk_mark_gen.h')

KIND = 0x6B
PALETTE = 7
PALETTE_AT = 0x01AB0F94         # /data.bin, the Talk screen's load
X, DY = 2, -8


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        src = aa_record_art.Src(Rom.open())
        w, h, rows = src.kind(KIND)
        pal = list(struct.unpack_from('<16H', src.data, PALETTE_AT))
    except (RomError, ValueError) as e:
        print(f'aa_talk_mark_gen: {e}', file=sys.stderr)
        return 1
    if w % 2 or w > 64 or h > 64:
        print(f'aa_talk_mark_gen: kind {KIND:#x} is {w} x {h}', file=sys.stderr)
        return 1
    px = bytearray()
    for r in rows:
        for x in range(0, w, 2):
            px.append(r[x] | r[x + 1] << 4)

    stamp = 'DO NOT' + ' COMMIT:'
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_talk_mark_gen.py.',
        '',
        '#ifndef __AA_TALK_MARK_GEN_H__',
        '#define __AA_TALK_MARK_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_TALK_MARK_W  {w}',
        f'#define AA_TALK_MARK_H  {h}',
        f'#define AA_TALK_MARK_X  {X}',
        f'#define AA_TALK_MARK_DY ({DY})',
        '',
        '// 4 bits a pixel, low nibble left; index 0 is transparent.',
        f'static const uint8_t aa_talk_mark[{len(px)}] = {{',
    ]
    for i in range(0, len(px), 16):
        lines.append('\t' + ', '.join(f'0x{b:02X}' for b in px[i:i + 16]) + ',')
    lines += [
        '};',
        '',
        '// OBJ palette 7 as the Talk screen loads it, in the Loopy\'s r<<10|g<<5|b.',
        'static const uint16_t aa_talk_mark_pal[16] = {',
        '\t' + ', '.join(f'0x{aa_record_art.ds_to_loopy(c):04X}' for c in pal[:8]) + ',',
        '\t' + ', '.join(f'0x{aa_record_art.ds_to_loopy(c):04X}' for c in pal[8:]) + ',',
        '};',
        '',
        '#endif',
        '',
    ]
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines))
    print(f'aa_talk_mark_gen: kind {KIND:#x}, {w} x {h}, palette {PALETTE}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

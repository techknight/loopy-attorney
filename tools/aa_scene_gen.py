#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_scene_gen.h: what a scene's set-up loads.

    python3 tools/aa_scene_gen.py

sub_020251E8, which state3_sub0 calls, reads a 0x250-byte table from
**/mes_all.bin at offset 4** (sub_02020998 takes a file name -- the
descriptors at 0x020B41C8, 0x020B41D4 and 0x020B41E0 are all the string
"mes_all.bin" -- plus an offset and a length), and then makes two loads
out of it:

  * one keyed by **language**, from the pair at table offset 0x240 +
    lang * 8, decompressed to 0x020DAD80;
  * one keyed by **language and part**, index lang + part * 2 into the
    pairs at table offset 0, decompressed to 0x0211E1C0.

`lang` is 1 for English (globals + 4).

**Only the English halves are compressed.**  Every odd entry carries an
LZ10 header and unpacks; every even one begins `33 00 00 00` followed by
an ascending run of 32-bit offsets, which is a different, uncompressed
format the DS release kept for the Japanese text.  This port is English
only (DIFFERENCES.md, Content), so it wants the odd entries, and all 37 of
them -- 36 parts and the font -- decode.  The generator checks that rather
than assuming it.

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_codec                             # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_scene_gen.h')

TABLE_AT = 4                    # into /mes_all.bin
TABLE_LEN = 0x250
LANG_PAIRS = 0x240              # where the language-keyed pairs start
ENGLISH = 1
PARTS = 36                      # 0x240 / 8 / 2


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        mes = Rom.open().file('/mes_all.bin')
    except RomError as e:
        print(f'aa_scene_gen: {e}', file=sys.stderr)
        return 1

    table = mes[TABLE_AT:TABLE_AT + TABLE_LEN]

    def entry(index):
        off, length = struct.unpack_from('<2I', table, index * 8)
        return off, length

    font_off, font_len = struct.unpack_from(
        '<2I', table, LANG_PAIRS + ENGLISH * 8)
    parts = [entry(ENGLISH + part * 2) for part in range(PARTS)]

    # Decode everything we are about to name, so a wrong offset is caught
    # here and not by a screen full of rubbish on the console.
    checked = []
    for off, length in [(font_off, font_len)] + parts:
        try:
            checked.append(len(aa_codec.decode(bytes(mes[off:off + length]))))
        except aa_codec.CodecError as e:
            print(f'aa_scene_gen: {off:#x} does not decode: {e}',
                  file=sys.stderr)
            return 1

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f"// {stamp} generated from the user's ROM by tools/aa_scene_gen.py.",
        '',
        '#ifndef __AA_SCENE_GEN_H__',
        '#define __AA_SCENE_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_SCENE_PARTS {PARTS}',
        '',
        '// Offsets into /mes_all.bin, English, all LZ10.',
        'typedef struct AaPacked {',
        '\tuint32_t at;',
        '\tuint32_t packed_len;',
        '\tuint32_t unpacked_len;',
        '} AaPacked;',
        '',
        '// Keyed by language; the original unpacks it to 0x020DAD80.',
        f'static const AaPacked aa_scene_font = '
        f'{{ 0x{font_off:08X}u, 0x{font_len:X}u, {checked[0]}u }};',
        '',
        '// Keyed by language and part; unpacked to 0x0211E1C0.',
        f'static const AaPacked aa_scene_text[{PARTS}] = {{',
    ]
    for (off, length), size in zip(parts, checked[1:]):
        lines.append(f'\t{{ 0x{off:08X}u, 0x{length:X}u, {size}u }},')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: the font and {PARTS} parts, all decoded to check')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

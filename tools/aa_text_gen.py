#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_text_gen.h: the tables the text engine reads.

    python3 tools/aa_text_gen.py

Four small tables of the game's ARM9, each found through the literal pool of
the routine that uses it:

  speed      sub_020249E8 (the interpreter): frames per glyph for the script's
             speed values 0..15, used when the language is English
  advance    sub_020245B8 (draw a glyph): the pen advance of glyphs 0..0x10F
  voice      the speaker opcode's handler (0x0202AADC): blip voice by speaker
  scan_args  sub_02024874 (centre a line): the argument counts its look-ahead
             steps over opcodes with.  These are NOT the handlers' true
             lengths for every opcode, and the original's centring depends on
             the difference, so the port's look-ahead uses this table too.

The output is the game's data: it is written under src/aa_gen/, which is
never committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import facts                # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_text_gen.h')

# Where each routine keeps the table's address (USA ROM).
# The four pool addresses are per image (tools/aa_facts.py).

SPEEDS = 16
ADVANCES = 0x110
OPCODES = 0x80


def tables(rom):
    arm9, base = rom.arm9(), rom.arm9_base

    def word(addr):
        return struct.unpack_from('<I', arm9, addr - base)[0]

    at = facts(rom)
    speed_at = word(at['POOL_SPEED']) - base
    advance_at = word(at['POOL_ADVANCE']) - base
    voice_at = word(at['POOL_VOICE']) - base
    scan_at = word(at['POOL_SCAN_ARGS']) - base
    # The voice table runs up to the table that follows it in the ARM9.
    voices = scan_at - voice_at
    if not 0 < voices <= 0x80:
        raise RomError(f'voice table: {voices} entries?')
    speed = [struct.unpack_from('<I', arm9, speed_at + 4 * i)[0] & 0xFF
             for i in range(SPEEDS)]
    advance = list(arm9[advance_at:advance_at + ADVANCES])
    voice = list(arm9[voice_at:voice_at + voices])
    scan = [struct.unpack_from('<H', arm9, scan_at + 2 * i)[0]
            for i in range(OPCODES)]
    return speed, advance, voice, scan


def c_array(ctype, name, values, per_line=16):
    # Declared here, defined once, in src/aa_text.c (AA_TEXT_GEN_DEFINE):
    # as static tables the core and the platform each carried a copy.
    lines = [f'extern const {ctype} {name}[{len(values)}];',
             '#ifdef AA_TEXT_GEN_DEFINE',
             f'const {ctype} {name}[{len(values)}] = {{']
    for i in range(0, len(values), per_line):
        lines.append('\t' + ', '.join(str(v) for v in values[i:i + per_line]) + ',')
    return lines + ['};', '#endif', '']


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        speed, advance, voice, scan = tables(Rom.open())
    except RomError as e:
        print(f'aa_text_gen: {e}', file=sys.stderr)
        return 1
    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_text_gen.py.',
        '',
        '#ifndef __AA_TEXT_GEN_H__',
        '#define __AA_TEXT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_TEXT_SPEEDS   {len(speed)}',
        f'#define AA_TEXT_ADVANCES {len(advance)}',
        f'#define AA_TEXT_VOICES   {len(voice)}',
        '',
    ]
    lines += c_array('uint8_t', 'aa_text_speed', speed)
    lines += c_array('uint8_t', 'aa_text_advance', advance)
    lines += c_array('uint8_t', 'aa_text_voice', voice)
    lines += c_array('uint16_t', 'aa_text_scan_args', scan)
    lines += ['#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(speed)} speeds, {len(advance)} advances, '
          f'{len(voice)} voices, {len(scan)} argument counts')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

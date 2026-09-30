#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_iface_gen.h: the interface sprites' art.

    python3 tools/aa_iface_gen.py [--check]

The trial's states put a few sprites of their own on the main screen --
the testimony's blinking marker, the cross-examination's two arrows, the
verdict's confetti, the penalty marks -- and the script's opcode 39 puts
up sprites of its own (src/aa_gen/aa_sprite_gen.h). Their tiles and
palettes are small blocks of /data.bin that the game copies into OBJ
VRAM (slot 0x0F) and the OBJ palette (slot 0x0E) as it goes
(AaPort_Transfer). platform/lp_sprite.c keeps those transfers as
references into the blocks this file carries, uncompressed, and draws
the OAM entries from them.

The blocks are the constants the core cites, one line each below; the
walker's census (host/port.c, WALK_CENSUS=1) over every part is what
said which the game asks for. Together they come to a few KB.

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

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_iface_gen.h')

# (name, /data.bin offset, length): the transfer sources the core cites.
BLOCKS = [
    # src/aa_vm.c: opcode 39's palette (OBJ palette 6, op_39's
    # DAT_020293AC); the tiles are sprite_blocks' below
    ('OP39_PAL', 0x01C043B4, 0x20),
    # src/aa_trial.c: the testimony's marker, its sheet and palette
    ('S5_SHEET', 0x01A961F4, 0x800),
    ('S5_PAL', 0x01AB0D34, 0x20),
    # src/aa_trial.c: the cross-examination's arrows, six 16x16 frames
    # (XE_ARROW_ART_1 on, the frame tables' 0x20-byte steps)
    ('XE_ARROWS', 0x01A8CE74, 0x300),
    # src/aa_state.c: SCENE_ART_3 / POPUP_PENALTY_AT, the penalty mark,
    # 16x16 -- and the ten frames of one breaking after it, which
    # sub_0202CF70 uploads one at a time from here (0x0202D080) --
    # and SCENE_ART_4 / POPUP_ART_3, palette 3
    ('SCENE_ART_3', 0x01A8D174, 0x500),
    ('SCENE_ART_4', 0x01A807B4, 0x20),
    # src/aa_state.c: the verdict's confetti, one tile and four palettes
    ('CONFETTI_TILE', 0x01A9A5D4, 0x20),
    ('CONFETTI_PALS', 0x01AB1034, 0x80),
    # src/aa_state.c: the pop-up's palettes
    ('POPUP_PENALTY_PAL', 0x01AB0BB4, 0x20),
    ('POPUP_THIRD_AT', 0x01C043B4, 0x20),
    ('ITEM_LAST_PAL', 0x01AB13B4, 0x20),
    # platform/lp_port.c: opcode 5D's caption bracket, group 0's art and
    # palette (sub_0202CEE4), and groups 1-2's (sub_0202CD08)
    ('CONTROL0_ART', 0x01A9A674, 0xC00),
    ('CONTROL0_PAL', 0x01AB10F4, 0x20),
    ('CONTROL1_ART', 0x01A9B274, 0x1900),
    ('CONTROL1_PAL', 0x01AB1114, 0x20),
]
SPRITE_COUNT = 0x20             # opcode 39's IDs cases 1-4 use
NO_VARIANT = 9
LIMIT = 32 * 1024               # what this is allowed to cost the cartridge


def sprite_blocks(rom):
    """The script sprites' art (tools/aa_sprite_gen.py's rows), deduplicated."""
    arm9, base = rom.arm9(), rom.arm9_base
    table, variants = facts(rom)['SPRITE_TABLE'], facts(rom)['SPRITE_VARIANTS']
    out = []
    seen = set()
    for i in range(SPRITE_COUNT):
        at = table + 0x10 * i - base
        off, size, _a0, _a1, _unused, variant = struct.unpack_from('<IHHHHH', arm9, at)
        if variant != NO_VARIANT:
            vat = variants + 8 * variant - base
            off, size = struct.unpack_from('<IH', arm9, vat)
        if size == 0 or (off, size) in seen:
            continue
        seen.add((off, size))
        out.append((f'SPRITE_{i}', off, size))
    return out


def gather(rom):
    data = rom.file('/data.bin')
    blocks = BLOCKS + sprite_blocks(rom)
    out = []
    for name, off, size in blocks:
        if off + size > len(data):
            raise RomError(f'{name}: {off:#x}+{size:#x} is past /data.bin')
        out.append((name, off, size, data[off:off + size]))
    return out


def main(argv):
    if argv and argv != ['--check']:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        blocks = gather(rom)
    except RomError as e:
        print(f'aa_iface_gen: {e}', file=sys.stderr)
        return 1
    total = sum(len(b[3]) for b in blocks)
    if total > LIMIT:
        print(f'aa_iface_gen: {total} bytes of interface art, over the {LIMIT}',
              file=sys.stderr)
        return 1
    if argv == ['--check']:
        print(f'aa_iface_gen: {len(blocks)} blocks, {total} bytes')
        return 0

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_iface_gen.py.',
        '',
        '#ifndef __AA_IFACE_GEN_H__',
        '#define __AA_IFACE_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_IFACE_BLOCKS {len(blocks)}',
        f'#define AA_IFACE_BYTES  {total}',
        '',
        '// One block the game transfers into OBJ VRAM or the OBJ palette:',
        '// where it is in /data.bin, how long, and where its bytes start',
        '// in aa_iface_bytes.',
        'typedef struct AaIfaceBlock {',
        '\tuint32_t source;',
        '\tuint16_t len;',
        '\tuint16_t offset;',
        '} AaIfaceBlock;',
        '',
        f'static const AaIfaceBlock aa_iface_block[{len(blocks)}] = {{',
    ]
    at = 0
    for name, off, size, _raw in blocks:
        lines.append(f'\t{{ 0x{off:08X}u, 0x{size:04X}u, 0x{at:04X}u }},   // {name}')
        at += size
    lines += ['};', '',
              f'static const uint8_t aa_iface_bytes[{total}] = {{']
    for name, _off, _size, raw in blocks:
        lines.append(f'\t// {name}')
        for i in range(0, len(raw), 24):
            lines.append('\t' + ''.join('0x%02X,' % b for b in raw[i:i + 24]))
    lines += ['};', '', '#endif', '']
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(blocks)} blocks, {total} bytes')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

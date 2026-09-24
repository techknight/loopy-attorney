#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_item_gen.h: where each court-record item's art is.

    python3 tools/aa_item_gen.py

sub_02030A3C(item) is what game states 7 and 8 call to put an item's
picture up, and it reads two indices out of a record table at 0x020AB048,
stride 0x18:

  [+0]  picks a 0x820-byte block -- 0x20 of palette then 0x800 of tiles --
        from 0x01B68614 (English) or 0x01B1DBB4 (Japanese).  That is the
        icon.
  [+6]  picks an 8-byte header from 0x01AE2EA8 / 0x01AB13D8, whose first
        word is an offset into 0x01AE2EA4 / 0x01AB13D4 and whose second is
        a length.  That block is **compressed**: the original copies it
        out, hands it to sub_020076B8 with a 0x1000-byte buffer, and
        uploads the result.  That is the larger picture.

Only the English bases are written: the port is English only
(DIFFERENCES.md, Content).

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses.
"""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_facts import FactsError, facts  # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_item_gen.h')

STRIDE = 0x18                   # the records at ITEM_TABLE (tools/aa_facts.py)
CHECK_ROWS = 0x2C                       # rows 0x2C.. are past the table (the 0x42 walk runs into data)

ICONS = 0x01B68614              # English; 0x01B1DBB4 is the Japanese one
ICON_SIZE = 0x820               # 0x20 palette + 0x800 tiles
HEADERS = 0x01AE2EA8            # 8 bytes each: offset, length
PICTURES = 0x01AE2EA4           # what the offset is from
ITEMS = 107                     # cases 1-4 reference 0..106


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        # The ARM9 as loaded, from the image itself: this used to read
        # build/nds/arm9.bin, which only an earlier manual extraction
        # left there, so a clean clone could not build.
        rom = Rom.open()
        arm9, arm9_base = rom.arm9(), rom.arm9_base
        table = facts(rom)
        records, check_table = table['ITEM_TABLE'], table['CHECK_TABLE']
        data = rom.file('/data.bin')
    except (RomError, FactsError, OSError) as e:
        print(f'aa_item_gen: {e}', file=sys.stderr)
        return 1

    rows = []
    for item in range(ITEMS):
        at = records - arm9_base + item * STRIDE
        if at + STRIDE > len(arm9):
            break
        icon = struct.unpack_from('<H', arm9, at)[0]
        pic = struct.unpack_from('<H', arm9, at + 6)[0]
        # +0xA: the item's Check -- an index into the twelve-byte table at
        # 0x020B1394 that sub_020905B8 opens on A from the detail, 0 for
        # an item with none (sub_0208368C decides the Check plate by it).
        check = struct.unpack_from('<H', arm9, at + 0xA)[0]
        head = HEADERS + pic * 8
        offset, length = struct.unpack_from('<2I', data, head)
        rows.append((icon, ICONS + icon * ICON_SIZE, PICTURES + offset, length, check))

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f"// {stamp} generated from the user's ROM by tools/aa_item_gen.py.",
        '',
        '#ifndef __AA_ITEM_GEN_H__',
        '#define __AA_ITEM_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_ITEMS {len(rows)}',
        '#define AA_ITEM_ICON_SIZE 0x820u        // 0x20 palette, 0x800 tiles',
        '',
        '// By item number, from the table at 0x020AB048 (sub_02030A3C):',
        '// where the icon is, and where the compressed picture is and how',
        '// long it is. All are offsets into /data.bin.',
        'typedef struct AaItemArt {',
        '\tuint32_t icon;                  // AA_ITEM_ICON_SIZE bytes',
        '\tuint32_t picture;               // compressed; unpacks to 0x1000',
        '\tuint32_t packed_len;',
        '} AaItemArt;',
        '',
        f'static const AaItemArt aa_item_art[{len(rows)}] = {{',
    ]
    for icon, icon_at, pic_at, length, check in rows:
        lines.append(f'\t{{ 0x{icon_at:08X}u, 0x{pic_at:08X}u, 0x{length:X}u }},')
    lines += [
        '};',
        '',
        '// +0xA of the same row: the item\'s Check (sub_0208368C), an index',
        '// into the table at 0x020B1390, or 0 for an item without one.',
        f'static const uint8_t aa_item_check[{len(rows)}] = {{',
    ]
    for n in range(0, len(rows), 16):
        lines.append('\t' + ' '.join(f'{r[4]}u,' for r in rows[n:n + 16]))
    # The Check table itself (sub_020905B8): (picture, pages, kind) rows,
    # 0x42 of them; a paged entry's pages follow the first other row with
    # the same picture (0x02090D3C). Kind 1 and 2 are the fifth case's
    # models.
    checks = []
    for n in range(CHECK_ROWS):
        at = check_table - arm9_base + n * 12
        checks.append(struct.unpack_from('<3I', arm9, at))
    lines += [
        '};',
        '',
        '// The Check table at 0x020B1390 (sub_020905B8), 0x42 rows of',
        '// (picture, pages, kind); the paged rows are found by picture.',
        f'#define AA_CHECK_ROWS {CHECK_ROWS}',
        'typedef struct AaCheckRow {',
        '\tuint16_t picture;',
        '\tuint8_t pages, kind;',
        '} AaCheckRow;',
        f'static const AaCheckRow aa_check_rows[{CHECK_ROWS}] = {{',
    ]
    for picture, pages, kind in checks:
        lines.append(f'\t{{ {picture & 0xFFFF}u, {pages & 0xFF}u, {kind & 0xFF}u }},')
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {len(rows)} items')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

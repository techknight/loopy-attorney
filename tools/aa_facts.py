#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Where each of the game's tables sits, per ROM image.

Two DS images carry this game's English data: the USA release (`AGYE`) and
the Japanese one (`AGYJ`, which has both languages in it).  Their *data* is
the same -- 14 of the 15 files are byte-identical, and cases 1-4's English
script matches to the byte (notes: rom.md) -- but their **ARM9 addresses
are not**, and not by one constant either.  The JP image inserts bytes in
two places, so an address moves by how many insertions it sits after:

    below 0x0204CDE8         +4
    0x0204DA1C upward,
      and most of the tables  +564
    the font widths, the
      opcode table and the
      choice tables           +544

The first boundary is **not** the DS-added block, which was the earlier
reading here and is wrong: the 560 bytes go in around 0x0204CE00, inside
the touch screen's own handlers, more than 100 KB below 0x02068000.  The
touch-state table at 0x020B48E0 is what caught it -- ten of its 29 entries
are main-code routines that move +564.  The change itself falls inside a
routine whose calls move with it, so it cannot be pinned closer than the
3 KB between those two addresses without disassembling; every address this
module holds is well clear of it.

(The +544 group sits after only one of the two insertions, 20 bytes short
of +564.)

So every tool asks here instead of holding an address of its own:

    from aa_facts import facts
    at = facts(rom)['PICTURE_TABLE']

Offsets into /data.bin are shared, because that file is identical in both
images; they stay where they are used.

How the JP column was derived, so it can be checked again: each table was
found by searching the JP ARM9 for the USA table's bytes (unique in every
case); the four literal pools are inside routines that move +4
(all four are below 0x0204CDE8, so the boundary above does not touch
them); and the opcode table, whose entries are all addresses, was found by
building what it must contain (+4 below 0x0205A000, +564 above) and
searching for that -- one match, which is a check on the split as much
as on the address.  `tools/aa_rom.py --compare` reports the first of those.
"""

# Keyed by the image's game code, which aa_rom reads from the header.
ARM9 = {
    'AGYE': {
        # **The build tools' own addresses** (2026-09-23), moved here from
        # the tools so that a JP image builds too. Tables, routines the
        # symbolic walks recognise by address, and the RAM blocks their
        # literal pools name. The JP column was found by content
        # (routines by their instructions with branch offsets and
        # pointer words masked; RAM blocks by the pool word of a
        # routine found that way; every match unique).
        'CURSOR_ART_TABLE': 0x020BAF78,         # tools/aa_cursor_gen.py
        'TAG_ROWS': 0x020A6950,                 # tools/aa_window_gen.py
        'PASTE_TABLE': 0x020C05B4,              # tools/aa_pack_paste.py
        'RECORD_PANEL_MAP': 0x020A6D38,         # tools/aa_pack_screens.py
        'GAME_OVER_DOOR_MAP': 0x020AFEFC,       # tools/aa_game_over_gen.py
        'WINDOW_PANEL_TABLE': 0x020A7068,       # tools/aa_window_gen.py
        'TEXTURE_RECORDS': 0x020B990C,          # tools/aa_record_art.py
        'OBJ_SHAPES': 0x020BAA9C,               # tools/aa_record_art.py
        'OBJ_SIZES': 0x020BAA3C,                # tools/aa_record_art.py
        'BUTTON_SETS': 0x020BC8AC,              # tools/aa_record_art.py
        'VERDICT_TABLES': (0x020B45B0, 0x020B4640),
        'PIECE_TABLE': 0x020B5764,              # tools/aa_piece_gen.py
        'ROOM_A_TABLE': 0x020B421C,             # state 4's [0], [5], per frame
        'ROOM_B_TABLE': 0x020B444C,
        'ROOM_C_TABLE': 0x020B44D8,
        'FN_STUB': 0x02028848,                  # the shared `bx lr`
        'FN_COPY': 0x02007498, 'FN_FILL': 0x0200744C,
        'FN_FLAG': 0x0201A144, 'FN_SETFLAG': 0x0201A170,
        'FN_MSG': 0x02028878, 'FN_MSGQ': 0x0202884C,
        'FN_MUSIC': 0x02025874, 'FN_CHAR': 0x020288A8,
        'FN_OBJECT': 0x02022328, 'FN_CHARAT': 0x0202252C,
        'FN_NOP': 0x0203640C,
        'FN_RECORD_MARK': 0x0202E910, 'FN_RECORD_MARK_XFER': 0x02019878,
        'RAM_GLOBALS': 0x020CEB08, 'RAM_SPOT_LIST': 0x020CE888,
        'RAM_INVEST': 0x020CDF24, 'RAM_ROOMS': 0x020CEC10,
        'RAM_TALK': 0x020CE608,
        'PICTURE_TABLE': 0x020A7A80,
        'VARIANT_TABLE': 0x020A6B68,
        'SLOT_TABLE': 0x020A8D4C,
        'ANIM_TABLE': 0x020A984C,
        'ANIM_VARIANTS': 0x020A8AC4,
        'ITEM_TABLE': 0x020AB048,
        'SHAPE_TABLE': 0x020A89B0,
        'FONT_WIDTHS': 0x020B3D08,
        # The glyph row-order table (16 rows x 8 source bytes) and the two
        # font bases in /data.bin -- English below glyph 0x100, the
        # Japanese font at and above it, indexed by the same number
        # (docs\text.md, sub_020209F8).
        'FONT_ROWS': 0x020B3C88,
        # The text window's tilemap rows, one byte a cell: 8 rows of 32
        # from row 16 down, written by sub_0201AA98 into the context's map
        # buffer (0x020D1C54 / 0x020D0C54). English and Japanese, chosen by
        # the language byte -- the Japanese box is two rows shorter
        # (docs\text.md).
        'WINDOW_MAP_EN': 0x020A6A68,
        'WINDOW_MAP_JP': 0x020A6968,
        'FONT_ENGLISH': 0x01BFC374,
        'FONT_JAPANESE': 0x01BCB374,
        'GAME_OVER_TABLE': 0x020AAB0C,
        # Per-part pointers to what the court record starts the part with
        # (sub_02031AE8, which state3_sub0 calls). The second of the three
        # per-section data pointers notes\docs\frame.md names.
        'RECORD_START_TABLE': 0x020B4334,
        # Per-section pointers to the rows sub_020304CC walks when an
        # item is presented (tools/aa_present_gen.py): the third of the
        # three per-section data pointers notes\docs\frame.md names.
        'PRESENT_TABLE': 0x020B43C0,
        # Per-section pointers to the rows sub_0203054C walks when an item
        # is presented against a statement in a cross-examination
        # (tools/aa_present_gen.py, the trial table): eight-byte rows of
        # statement, item, the message it earns, a flag of group 0 that
        # must be set (0xFF: none) and a byte that keeps the window up
        # when 0; the statement 0xFFFF ends a table.
        'TRIAL_PRESENT_TABLE': 0x020B42A8,
        # The trial's evidence-examine rows (touch state 0E's mode 5,
        # 0x0204EF00; tools/aa_xexam_gen.py): 0x2C-byte rows indexed by
        # opcode 3E's byte -- two quadrilaterals of four points, then the
        # message each earns and the miss's. Cases 1-4 use rows 0-6 of
        # thirteen; row 13 on is other data.
        'XEXAM_TABLE': 0x020AAD9C,
        'XEXAM_ROWS': 13,
        # game state 10's sub-state 5 (0x02027198): the game state each part
        # starts in, one byte a part (3 the dialogue, 4 the investigation)
        'PART_STATE_TABLE': 0x020AAAE8,
        # The court record's Check table (sub_020905B8): twelve-byte rows
        # of (picture, pages, kind), indexed by an item's +0xA; a paged
        # entry's pages follow the first other row with the same picture.
        'CHECK_TABLE': 0x020B1390,
        'SPRITE_TABLE': 0x020AAB9C,
        'SPRITE_VARIANTS': 0x020AAB54,
        'SLIDE_TABLES': 0x020AAFD8,
        # The scene's frame (sub_0201F110) streams the courtroom strip
        # under a character slide by a column from one of two tables of
        # sixteen halfwords, indexed by the slide's counter / 2: A for
        # kinds 0-1 (and 4-5 from 0x82), B for kinds 2-3 (from 0x82).
        'SLIDE_COLUMNS': (0x020B3BA0, 0x020B3BC0),
        'OPCODE_TABLE': 0x020B3F98,
        'CHOICE_RECORDS': 0x020B4954,
        'CHOICE_BUTTONS': 0x020B52B4,
        'POOL_SPEED': 0x02024D54,
        'POOL_ADVANCE': 0x02024870,
        'POOL_VOICE': 0x0202AB90,
        'POOL_SCAN_ARGS': 0x020249A8,
        # The eight investigation sections' Talk tables, in section order
        # (1, 3, 5, 7, 9, 11, 13, 15).  sec01_a and its siblings copy one
        # into the BSS the Talk screen reads; each is 0x14-byte records
        # ending in a 0xFF first byte.  JP: found by content, +564 like the
        # other tables, one match each.
        'TALK_TABLES': (0x020AC884, 0x020ACDB4, 0x020AD410, 0x020ADFDC,
                        0x020AE700, 0x020AEEE4, 0x020AF7E8, 0x020AFE0C),
    },
    'AGYJ': {
        # The build tools' own (see the USA column): tables +544 (the
        # panel map +564, the paste table +664), routines +0 or +4, the
        # RAM +0x2A0.
        'CURSOR_ART_TABLE': 0x020BB198,
        'TAG_ROWS': 0x020A6B84,
        'PASTE_TABLE': 0x020C084C,
        'RECORD_PANEL_MAP': 0x020A6F6C,
        'GAME_OVER_DOOR_MAP': 0x020B0130,
        # Found by content (2026-09-30): the panel table and the shapes,
        # sizes and texture records whole; the texture records with
        # their name pointers masked; the button sets, four of them, at
        # +664 -- a displacement of its own, which is why no rule here
        # stands in for a search.
        'WINDOW_PANEL_TABLE': 0x020A729C,
        'TEXTURE_RECORDS': 0x020B9B2C,
        'OBJ_SHAPES': 0x020BACBC,
        'OBJ_SIZES': 0x020BAC5C,
        'BUTTON_SETS': 0x020BCB44,
        'VERDICT_TABLES': (0x020B47D0, 0x020B4860),
        'PIECE_TABLE': 0x020B5984,
        'ROOM_A_TABLE': 0x020B443C,
        'ROOM_B_TABLE': 0x020B466C,
        'ROOM_C_TABLE': 0x020B46F8,
        'FN_STUB': 0x0202884C,
        'FN_COPY': 0x02007498, 'FN_FILL': 0x0200744C,
        'FN_FLAG': 0x0201A144, 'FN_SETFLAG': 0x0201A170,
        'FN_MSG': 0x0202887C, 'FN_MSGQ': 0x02028850,
        'FN_MUSIC': 0x02025878, 'FN_CHAR': 0x020288AC,
        'FN_OBJECT': 0x0202232C, 'FN_CHARAT': 0x02022530,
        'FN_NOP': 0x02036410,
        'FN_RECORD_MARK': 0x0202E914, 'FN_RECORD_MARK_XFER': 0x02019878,
        'RAM_GLOBALS': 0x020CEDA8, 'RAM_SPOT_LIST': 0x020CEB28,
        'RAM_INVEST': 0x020CE1C4, 'RAM_ROOMS': 0x020CEEB0,
        'RAM_TALK': 0x020CE8A8,
        'PICTURE_TABLE': 0x020A7CB4,
        'VARIANT_TABLE': 0x020A6D9C,
        'SLOT_TABLE': 0x020A8F80,
        'ANIM_TABLE': 0x020A9A80,
        'ANIM_VARIANTS': 0x020A8CF8,
        'ITEM_TABLE': 0x020AB27C,
        # The USA table's 528 bytes (0x2C rows of 12) occur once in the
        # JP ARM9, here: +564.
        'CHECK_TABLE': 0x020B15C4,
        'SHAPE_TABLE': 0x020A8BE4,
        'FONT_WIDTHS': 0x020B3F28,
        # +564, and found the way this module insists on: the USA table's
        # 256 bytes occur exactly once in the JP ARM9, at 0x020A6C9C.
        'WINDOW_MAP_EN': 0x020A6C9C,
        'WINDOW_MAP_JP': 0x020A6B9C,
        'GAME_OVER_TABLE': 0x020AAD40,
        # **+544, not +564, and its contents move the other way.** Derived
        # as this module insists: the 32 USA pointers each plus 564,
        # searched for as bytes in the JP ARM9 -- one match, at 0x020B4554,
        # which is the USA address plus 544. So the table is in the +544
        # group (with the font widths, the opcode table and the choice
        # tables) while the lists it points at are in the +564 one. Adding
        # one constant to both would have been wrong, and quietly.
        'RECORD_START_TABLE': 0x020B4554,
        'SPRITE_TABLE': 0x020AADD0,
        'SPRITE_VARIANTS': 0x020AAD88,
        'SLIDE_TABLES': 0x020AB20C,
        # **+544, not the +564 once derived for them**: found by content
        # (2026-09-23), the USA tables' first 32 bytes once each here. The
        # derived address was past the course and failed the JP build.
        'SLIDE_COLUMNS': (0x020B3DC0, 0x020B3DE0),
        # The rest found the same way on 2026-09-23, one match each: the
        # data tables by their bytes, the pointer tables by their words
        # with every ARM9 pointer moved +564 (the tables themselves sit
        # +544, as RECORD_START_TABLE does). /data.bin is byte-identical
        # in the two images, so the font offsets into it are the USA's.
        'FONT_ROWS': 0x020B3EA8,
        'FONT_ENGLISH': 0x01BFC374,
        'FONT_JAPANESE': 0x01BCB374,
        'PRESENT_TABLE': 0x020B45E0,
        'TRIAL_PRESENT_TABLE': 0x020B44C8,
        'XEXAM_TABLE': 0x020AAFD0,
        'XEXAM_ROWS': 13,
        'PART_STATE_TABLE': 0x020AAD1C,
        'OPCODE_TABLE': 0x020B41B8,
        'CHOICE_RECORDS': 0x020B4B74,
        'CHOICE_BUTTONS': 0x020B54D4,
        'POOL_SPEED': 0x02024D58,
        'POOL_ADVANCE': 0x02024874,
        'POOL_VOICE': 0x0202AB94,
        'POOL_SCAN_ARGS': 0x020249AC,
        'TALK_TABLES': (0x020ACAB8, 0x020ACFE8, 0x020AD644, 0x020AE210,
                        0x020AE934, 0x020AF118, 0x020AFA1C, 0x020B0040),
    },
}


class FactsError(Exception):
    """No addresses are known for that image."""


def facts(rom):
    """-> the table addresses for the image `rom` was opened from."""
    try:
        return ARM9[rom.code]
    except KeyError:
        raise FactsError(
            f'no table addresses for game code {rom.code!r}\n'
            f'  aa_facts knows: {", ".join(sorted(ARM9))}') from None


def main(argv):
    if argv:
        print('usage: aa_facts.py', file=__import__('sys').stderr)
        return 2
    keys = sorted(set().union(*(d.keys() for d in ARM9.values())))
    codes = sorted(ARM9)
    print(f'{"table":18s}' + ''.join(f'{c:>14s}' for c in codes) + '   moved')
    for k in keys:
        row = [ARM9[c].get(k) for c in codes]
        # a few entries are a tuple of addresses; show the first and count
        first = [v[0] if isinstance(v, tuple) else v for v in row]
        moved = ('' if None in first
                 else f'{first[1] - first[0]:+d}')
        if any(isinstance(v, tuple) for v in row):
            moved += f'   ({len(row[0])} addresses, the first shown)'
        print(f'{k:18s}'
              + ''.join(f'{v:#014x}' if v else f'{"-":>14s}' for v in first)
              + f'   {moved}')
    return 0


if __name__ == '__main__':
    import sys
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The screens whose art the pack carries whole.

    from aa_pack_screens import (record_panel, record_marks, verdict_word,
                                 slide_strip)

The court record's panel, the record's two marks and the verdict's word
are assembled rather than copied: each is put back together here from
the ARM9's own tables and /data.bin, in the form the Loopy wants, and
each refuses a ROM that does not match what the disassembly says. The
courtroom's slide strip is the one asset carried as the DS has it, its
palette alone re-written.

Split out of tools/aa_pack_gen.py, which passed the commit guard's 64 KB
when the marks went in, and again when the strip's palette did. They
belong together: each is one screen's furniture, each takes only `rom`
or `/data.bin`, and the only thing they shared with the rest of that
file was `loopy_words`.
"""
import struct

from aa_facts import facts
from aa_pack_util import loopy_words


# -- the court record's panel ----------------------------------------------
#
# The frame the record draws behind an item's three blocks. Three pieces,
# each read from the ARM9 or /data.bin rather than guessed
# (notes\docs\frame.md):
#
#   map      0x020A6D38, 12 rows x 34 entries      (the ARM9)
#   tiles    /data.bin 0x01A817F4, 35 tiles        (sub_02030D60)
#   palette  /data.bin 0x01A817D4, 16 colours      (its slot 0x11)
#
# The writer at ~0x0201B280 copies twelve rows out of the map and adds
# 0x80 to every tile number, which is where sub_02030D60 lands the tiles
# (0x1000 / 32), so the table's numbers are 0..34 as they stand. **All 35
# are used and no cell is out of range**, which is the check that the map
# and the tiles belong together -- the generator asserts it.
#
# Index 0 is the DS's transparent green, so the two windows are holes and
# the item's icon, name and detail show through them.
#
# The BG layer it goes on is scrolled 8 pixels (the pop-up's entry writes
# 8 to the display shadow's +0x10), which puts the panel's left window
# exactly on the icon's (x, 24) -- so the port draws it at x = -8.
# The panel's map: RECORD_PANEL_MAP in tools/aa_facts.py.
RECORD_PANEL_TILES = 0x01A817F4
RECORD_PANEL_PAL = 0x01A817D4
RECORD_PANEL_ROWS, RECORD_PANEL_COLS = 12, 34
RECORD_PANEL_X = -8


def record_panel(rom):
    """-> (payload, width, height) for the record's panel, flat 4bpp."""
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    panel_map = facts(rom)['RECORD_PANEL_MAP']
    w, h = RECORD_PANEL_COLS * 8, RECORD_PANEL_ROWS * 8
    tiles = data[RECORD_PANEL_TILES:RECORD_PANEL_TILES + 0x460]
    have = len(tiles) // 32

    out = bytearray(w * h // 2)
    used = set()
    for r in range(RECORD_PANEL_ROWS):
        for c in range(RECORD_PANEL_COLS):
            at = panel_map - base + 2 * (r * RECORD_PANEL_COLS + c)
            v = struct.unpack_from('<H', arm9, at)[0]
            t = v & 0x3FF
            if t >= have:
                raise ValueError(f'panel cell ({r}, {c}) wants tile {t} of '
                                 f'{have}: the map and the tiles do not match')
            used.add(t)
            for row in range(8):
                src = tiles[t * 32 + row * 4:t * 32 + row * 4 + 4]
                dst = (r * 8 + row) * (w // 2) + c * 4
                out[dst:dst + 4] = src
    if len(used) != have:
        raise ValueError(f'panel uses {len(used)} of {have} tiles; the map '
                         f'and the tiles were expected to match exactly')
    cols = [(c & 31, (c >> 5) & 31, (c >> 10) & 31)
            for c in struct.unpack_from('<16H', data, RECORD_PANEL_PAL)]
    return bytes(out) + loopy_words(cols), w, h


# -- the record screen's four marks (sub_0202E910) --------------------------
#
# Five transfers in a row, and this walks the routine for them rather
# than carrying their addresses, the way tools/aa_room_gen.py walks the
# investigation's entry routines:
#
#     sub_02019878(0x01A8D174, 0x3E00, 0x80, 0x0F);   // tile 124
#     sub_02019878(0x01A8D174, 0x3E00, 0x80, 0x0F);   // the same, twice
#     sub_02019878(0x01AB0BB4, 0x0060, 0x20, 0x0E);   // **palette 3**
#     sub_02019878(0x01A8CE74, 0x3A00, 0x80, 0x0F);   // tile 116
#     sub_02019878(0x01A8CFF4, 0x3A80, 0x80, 0x0F);   // tile 117
#
# Kind 0x0F is this screen's sprite VRAM and 0x0E its palettes; 0x3E00 /
# 128 is tile 124 and 0x60 / 0x20 is palette 3, which is exactly what
# sub_02030C68 names in attr2 0x307C and 0x307D.  The second transfer
# really is the first repeated, so **nothing uploads tile 125** -- it
# keeps the 128 bytes that follow tile 124's source, which is where the
# fourth mark comes from here.
#
# **Rendered before being named** (notes\docs\frame.md): 0x01A8D174 is
# a blue "!", the 128 bytes after it a blue "?", and the other two a
# white left and right triangle.  The M4 note that called OAM 34 and 35
# "the page arrows" was a reading from position alone; the arrows are
# tiles 116 and 117.
# sub_0202E910 and the transfer it calls, sub_02019878: FN_RECORD_MARK and
# FN_RECORD_MARK_XFER in tools/aa_facts.py.
RECORD_MARK_TILE = 0x3E00       # OAM 34/35's attr2 is 0x307C / 0x307D
RECORD_MARK_PAL_AT = 0x60       # palette 3
RECORD_MARK_SIDE = 16
RECORD_MARK_BYTES = 0x80        # 16 x 16 at 4 bits
RECORD_MARK_SCAN = 0x80


def _mark_transfers(arm9, base, where):
    """-> the five (src, dst, n, kind) sub_0202E910 makes, in order."""
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    at, xfer = where['FN_RECORD_MARK'], where['FN_RECORD_MARK_XFER']
    regs, out = {}, []
    for ins in md.disasm(arm9[at - base:at - base + RECORD_MARK_SCAN], at):
        op = ins.op_str
        if ins.mnemonic == 'ldr' and 'pc, #' in op:
            d = op.split(',')[0]
            try:
                off = int(op.split('pc, #')[1].split(']')[0], 0)
            except ValueError:
                continue
            regs[d] = struct.unpack_from('<I', arm9,
                                         ins.address + 8 + off - base)[0]
        elif ins.mnemonic == 'mov' and op.count(', #') == 1:
            d, v = op.split(', ')
            try:
                regs[d] = int(v[1:], 0)
            except ValueError:
                regs.pop(d, None)
        elif ins.mnemonic == 'bl':
            if int(op[1:], 0) == xfer:
                out.append(tuple(regs.get(k) for k in ('r0', 'r1', 'r2',
                                                       'r3')))
        elif ins.mnemonic in ('bx', 'pop', 'ldm'):
            break
    return out


def record_marks(rom):
    """-> (payload, side, count, names) for the record screen's marks.

    `payload` is the four 16x16 sprites flattened one after another,
    4bpp, with the sixteen colours of palette 3 after them, like every
    other picture in the pack.
    """
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    calls = _mark_transfers(arm9, base, facts(rom))
    if len(calls) != 5 or any(None in c for c in calls):
        raise ValueError(f'sub_0202E910 makes {len(calls)} readable '
                         f'transfers, not five')

    tiles = [c for c in calls if c[3] == 0x0F]
    pals = [c for c in calls if c[3] == 0x0E]
    if len(tiles) != 4 or len(pals) != 1:
        raise ValueError(f'sub_0202E910 uploads {len(tiles)} sprites and '
                         f'{len(pals)} palettes, not four and one')
    if any(c[2] != RECORD_MARK_BYTES for c in tiles):
        raise ValueError('a mark is not 0x80 bytes, so it is not 16 x 16')
    if pals[0][1] != RECORD_MARK_PAL_AT or pals[0][2] != 0x20:
        raise ValueError(f'the palette goes to {pals[0][1]:#x} for '
                         f'{pals[0][2]:#x} bytes, not palette 3')
    if tiles[0][:2] != tiles[1][:2]:
        raise ValueError('the first two transfers were expected to be the '
                         'same one repeated, and are not')
    if tiles[0][1] != RECORD_MARK_TILE:
        raise ValueError(f'the marks land at {tiles[0][1]:#x}, not '
                         f'{RECORD_MARK_TILE:#x}')

    # The "?" is the 128 bytes after the "!", because nothing uploads
    # tile 125 and that is what the screen before leaves there.
    srcs = [tiles[0][0], tiles[0][0] + RECORD_MARK_BYTES,
            tiles[2][0], tiles[3][0]]
    names = ('BANG', 'QUERY', 'LEFT', 'RIGHT')

    side = RECORD_MARK_SIDE
    out = bytearray()
    for src in srcs:
        flat = bytearray(side * side // 2)
        for t in range(4):
            tx, ty = (t & 1) * 8, (t >> 1) * 8
            for row in range(8):
                o = (ty + row) * (side // 2) + tx // 2
                flat[o:o + 4] = data[src + t * 32 + row * 4:
                                     src + t * 32 + row * 4 + 4]
        out += flat
    cols = [(c & 31, (c >> 5) & 31, (c >> 10) & 31)
            for c in struct.unpack_from('<16H', data, pals[0][0])]
    return bytes(out) + loopy_words(cols), side, len(srcs), names



# -- the verdict's word (game state 9) --------------------------------------
#
# "Guilty" is six letters and "NotGuilty" nine, from the tables at
# 0x020B45B0 and 0x020B4640 (notes\docs\frame.md). A record is 0x18
# bytes:
#
#     +0x00 delay   +0x04,+0x06 x, y at the start
#     +0x08,+0x0A x, y at the end     +0x0C,+0x0E scale, start and end
#     +0x10 the /data.bin source      +0x14 its length
#
# x and y are the same at both ends in every record of both tables; only
# the scale moves, 0x200 to 0x100, so **the letters zoom** from double
# size over five steps after their own delay.
#
# Nine distinct pieces between the two words -- the nine-record table's
# last six are the six-record table's -- 12,288 bytes, at 4bpp in the
# DS's 1D sprite order. The **palettes start at 0x01AB1034**: six
# sixteen-colour sets one after the other. The letters draw in palette 5
# (the OAM constant 0x507C), which the verdict's first frame fills with
# the word's own set (0x0202D91C-0x0202D950): set 4 (0x01AB10B4) for
# Guilty, dark letters edged in white; set 5 (0x01AB10D4) for Not
# Guilty, white ones edged in grey. Sets 0-3 are the confetti's, which
# Not Guilty's step 5 sends over palettes 5-8 (white, then magenta,
# green, cyan; it picks `(rng & 3) + 5`), so its letters turn to set 0's
# white edged in black from there. Until 2026-10-26 the port drew both
# words in set 0 throughout.
VERDICT_COUNTS = (6, 9)         # VERDICT_TABLES in tools/aa_facts.py
VERDICT_STRIDE = 0x18
VERDICT_PAL = 0x01AB1034
VERDICT_PALS = 6


def verdict_word(rom):
    """-> (pieces, words, palettes).

    `pieces` is every distinct letter, flattened to its own width; each
    is (payload, width, height). `words` is
    [(which, [(delay, x, y, scale0, scale1, piece)])] for the six- and
    nine-letter tables. `palettes` is the four sets, as Loopy words.
    """
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base

    pieces, index, words = [], {}, []
    for at, n in zip(facts(rom)['VERDICT_TABLES'], VERDICT_COUNTS):
        letters = []
        for i in range(n):
            o = at - base + VERDICT_STRIDE * i
            delay = struct.unpack_from('<I', arm9, o)[0]
            x0, y0, x1, y1 = struct.unpack_from('<4h', arm9, o + 4)
            s0, s1 = struct.unpack_from('<2h', arm9, o + 0x0C)
            src, length = struct.unpack_from('<2I', arm9, o + 0x10)
            if (x0, y0) != (x1, y1):
                raise ValueError(f'verdict {at:#x}[{i}] moves as well as '
                                 f'scaling: ({x0},{y0}) -> ({x1},{y1})')
            if (src, length) not in index:
                w = 64 if length == 0x800 else 32
                h = 64
                flat = bytearray(w * h // 2)
                blob = data[src:src + length]
                for t in range(length // 32):
                    tx, ty = (t % (w // 8)) * 8, (t // (w // 8)) * 8
                    for row in range(8):
                        at2 = (ty + row) * (w // 2) + tx // 2
                        flat[at2:at2 + 4] = blob[t * 32 + row * 4:
                                                 t * 32 + row * 4 + 4]
                index[(src, length)] = len(pieces)
                pieces.append((bytes(flat), w, h))
            letters.append((delay, x0, y0, s0, s1, index[(src, length)]))
        words.append((n, letters))

    pals = []
    for p in range(VERDICT_PALS):
        cols = [(c & 31, (c >> 5) & 31, (c >> 10) & 31)
                for c in struct.unpack_from('<16H', data, VERDICT_PAL + 32 * p)]
        pals.append(loopy_words(cols))
    return pieces, words, pals


# -- the courtroom's slide strip -------------------------------------------
#
# 648 x 192 at 4bpp as 24 rows of 81 tiles behind a 0x20-byte palette:
# the 62,240 bytes at /data.bin 0x021F2F00 that sub_02017F44 reads whole
# for opcode 1A and sub_0201F110 streams sideways (notes\docs\frame.md).
# The port reads it in place from the cartridge, a window at a time:
# there is no RAM to unpack it into, so the tiles stay as they are. The
# palette alone is re-written as the Loopy's words, like every other
# palette in the pack, since the scene writes it straight (a first cut
# left the DS's words in, and the courtroom slid past in magenta and
# cyan).
STRIP_AT, STRIP_LEN = 0x021F2F00, 0xF320


def slide_strip(data):
    """/data.bin -> the strip's bytes, or None when the file is short."""
    strip = data[STRIP_AT:STRIP_AT + STRIP_LEN]
    if len(strip) != STRIP_LEN:
        return None
    colours = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
               for w in struct.unpack_from('<16H', strip, 0)]
    out = loopy_words(colours) + strip[0x20:]
    assert len(out) == STRIP_LEN
    return out

#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The size census: what the scripts of a set of cases reference, and how
big it is under candidate packings.

    python3 tools/aa_census.py            # cases 1-4 (script sections 0-16)
    python3 tools/aa_census.py FIRST LAST # another range of sections

The asset set comes from the scripts (tools/aa_script.py): pictures from
opcodes 1B and 55, characters' sprite pairs from opcode 1E's slot numbers,
objects' pairs from opcode 2F's animation IDs.  English variants are used
where the game would use them.  Assets the scripts do not name (interface
pieces, court-record items, anything scene code creates) are not in it.

Each class is sized as the DS stores it, raw, under the cartridge's baseline
LZSS (tools/aa_lz.py; decodes in a few dozen SH-1 instructions), and under
two standard-library codecs that stand in for stronger ones: deflate (an
LZ77 + Huffman decoder is practical on the SH-1 for assets unpacked at a
scene change) and LZMA (a bound on what general-purpose packing can do; too
heavy for the console).  Structure-aware packing -- cropping, deltas
between frames, tile dictionaries -- is measured separately.
"""
import lzma
import struct
import sys
import zlib

import aa_codec
import aa_gfx
import aa_lz
import aa_script
from aa_arc import Archive
from aa_mes import Script
from aa_rom import Rom, RomError

# Addresses in the USA ROM's ARM9 (notes: gfx_formats.md).
VARIANT_TABLE = 0x020A6B68      # pictures: (offset, size) per English variant
SLOT_TABLE = 0x020A8D4C         # 704 x (u16 pair, u16 header offset)
SLOT_COUNT = 704
ANIM_TABLE = 0x020A984C         # 184 x 0x18-byte records, by animation ID
ANIM_COUNT = 184
ANIM_VARIANTS = 0x020A8AC4      # 27 x 0x18-byte English variant records
ANIM_VARIANT_COUNT = 27
PAIR_ARCHIVE = 0x02202220       # /data.bin: 281 pairs of raw blobs
# Court-record items (sub_02030A3C): a table of 0x18-byte records by item
# number -- u16 icon, u16 -, u16 small block (English), u16 large block --
# and the English resources in /data.bin.
ITEM_TABLE = 0x020AB048
ITEM_MASK = 0x3FFF              # opcodes 17/18/19: bit 15 = which list, 14 = pop-up
ITEM_ICONS = 0x01B68614         # raw records of 0x820 bytes (palette + 64x64)
ITEM_ICON_SIZE = 0x820
ITEM_LARGE = 0x01AE2EA4         # archive of LZ10 blocks unpacking to 0x1000
ITEM_SMALL = 0x01B14878         # archive of LZ10 blocks unpacking to 0x400
# Pictures the game's general code loads by constant ID (the call sites of
# the picture loader sub_0201EC30 in routines below 0x02068000: the scene
# set-up sub_02025F30, sub_0202F690, sub_0204673C, sub_0204EF00,
# sub_0204FFE4, sub_0205AF68).  An upper bound for cases 1-4: a screen among
# them may turn out to be the fifth case's alone.
GENERAL_PICTURES = (0x01, 0x0C, 0x43, 0x48, 0x6F, 0x70, 0x74, 0xDA, 0xDB, 0xF1)
# Objects the general code creates by constant animation ID (the call sites
# of sub_02022328, the tail call into sub_020221AC, below 0x02068000).  Six
# more call sites take their ID at run time and are not covered here.
GENERAL_OBJECTS = (0x01, 0x02, 0x04, 0x0B, 0x0C, 0x15, 0x18, 0x19, 0x3E, 0x44,
                   0x45, 0x46, 0x47, 0x4E, 0x4F)


def referenced(script, sections):
    """-> (picture IDs, character slots, object animation IDs, item numbers)."""
    pictures, slots, objects, items = set(), set(), set(), set()
    for s in sections:
        msgs, _ = script.section(s)
        for i in msgs:
            for _off, op, a in aa_script.decode(msgs[i])[0]:
                if op in (0x1B, 0x55):
                    pictures.add(a[0] & 0x7FFF)
                elif op == 0x1E:
                    slots.update(a[1:3])
                elif op == 0x2F and a[1]:
                    objects.add(a[0])
                elif op == 0x17:                # add an item
                    items.add(a[0] & ITEM_MASK)
                elif op == 0x19:                # replace one item by another
                    items.update((a[0] & ITEM_MASK, a[1] & ITEM_MASK))
    return pictures, slots, objects, items


def item_blobs(rom, data, items):
    """-> [raw icon records and unpacked blocks], size as on the DS."""
    arm9, base = rom.arm9(), rom.arm9_base
    large, small = Archive(data, ITEM_LARGE), Archive(data, ITEM_SMALL)
    icons, larges, smalls = set(), set(), set()
    for i in items:
        icon, _, sm, lg = struct.unpack_from('<4H', arm9,
                                             ITEM_TABLE + 0x18 * i - base)
        icons.add(icon)
        if sm < len(small):
            smalls.add(sm)
        if lg < len(large):
            larges.add(lg)
    out, ds = [], 0
    for k in sorted(icons):
        rec = data[ITEM_ICONS + ITEM_ICON_SIZE * k:
                   ITEM_ICONS + ITEM_ICON_SIZE * (k + 1)]
        out.append(rec)
        ds += len(rec)
    for arc, ids in ((large, larges), (small, smalls)):
        for k in sorted(ids):
            out.append(aa_codec.decode(arc.entry(k)))
            ds += len(arc.entry(k))
    return out, ds


def picture_blobs(rom, data, ids):
    """-> [raw picture bytes (palette + pixels)], DS-packed total."""
    arm9, base = rom.arm9(), rom.arm9_base
    recs = aa_gfx.picture_records(rom)
    out, packed = [], 0
    for i in sorted(ids):
        if i >= len(recs) or not recs[i][0]:
            continue
        off, size, _flags, variant = recs[i]
        if variant != aa_gfx.NO_VARIANT:
            off, size = struct.unpack_from(
                '<2I', arm9, VARIANT_TABLE + 8 * variant - base)
        try:
            arc = Archive(data, off)
        except Exception:
            continue                    # the two records in the other format
        packed += size
        out.append(arc.entry(0) + b''.join(
            aa_codec.decode(arc.entry(k)) for k in range(1, len(arc))))
    return out, packed


def pair_numbers(rom, slots, objects):
    """-> the sprite pairs behind character slots and object animation IDs
    (the English variant record where an object has one)."""
    arm9, base = rom.arm9(), rom.arm9_base
    slot = [struct.unpack_from('<2H', arm9, SLOT_TABLE + 4 * i - base)
            for i in range(SLOT_COUNT)]
    pairs = {slot[s][0] for s in slots if s < SLOT_COUNT}
    for i in objects:
        if i >= ANIM_COUNT:
            continue
        rec = struct.unpack_from('<6I', arm9, ANIM_TABLE + 0x18 * i - base)
        if rec[5] != 0xFFFF and rec[5] < ANIM_VARIANT_COUNT:
            rec = struct.unpack_from('<6I', arm9,
                                     ANIM_VARIANTS + 0x18 * rec[5] - base)
        pairs.add(slot[rec[0] & 0xFFFF][0])
    return pairs


def pair_blobs(data, pairs):
    arc = Archive(data, PAIR_ARCHIVE)
    return [arc.entry(2 * p) + arc.entry(2 * p + 1)
            for p in sorted(pairs) if 2 * p + 1 < len(arc)]


def sizes(blobs):
    raw = sum(len(b) for b in blobs)
    lzss = sum(len(aa_lz.compress(b)) for b in blobs)
    defl = sum(len(zlib.compress(b, 9)) for b in blobs)
    xz = sum(len(lzma.compress(b, format=lzma.FORMAT_RAW, filters=[
        {'id': lzma.FILTER_LZMA2, 'preset': 9 | lzma.PRESET_EXTREME}]))
        for b in blobs)
    return raw, lzss, defl, xz


CASES_1_TO_4 = (0, 16)          # script sections (notes: script_vm.md)


def classes(rom, first=CASES_1_TO_4[0], last=CASES_1_TO_4[1]):
    """-> [(class name, [unpacked assets], size as the DS stores them)] for
    script sections first..last: the one definition of the asset set, shared
    by this report, the decoder check and the budget check."""
    data = rom.file('/data.bin')
    script = Script(rom.file('/mes_all.bin'))
    sections = range(first, last + 1)
    pictures, slots, objects, items = referenced(script, sections)
    pics, pics_ds = picture_blobs(rom, data, pictures)
    code_pics, code_pics_ds = picture_blobs(
        rom, data, set(GENERAL_PICTURES) - pictures)
    named_pairs = pair_numbers(rom, slots, objects)
    prs = pair_blobs(data, named_pairs)
    code_prs = pair_blobs(data, pair_numbers(rom, (), GENERAL_OBJECTS)
                          - named_pairs)
    its, its_ds = item_blobs(rom, data, items)
    text = [script.raw(s) for s in sections]
    text_ds = sum(len(script.arc.entry(2 * s + script.language))
                  for s in sections)
    return [('pictures', pics, pics_ds),
            ('pictures from code', code_pics, code_pics_ds),
            ('sprite pairs', prs, sum(len(b) for b in prs)),
            ('sprite pairs from code', code_prs,
             sum(len(b) for b in code_prs)),
            ('court-record graphics', its, its_ds),
            ('script sections', text, text_ds)]


def main(argv):
    first, last = ((int(argv[0]), int(argv[1])) if len(argv) == 2
                   else CASES_1_TO_4)
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_census: {e}', file=sys.stderr)
        return 1

    print(f'script sections {first}-{last}; sizes in bytes, each asset packed '
          f'on its own')
    print(f'{"":26s}{"count":>6s}{"as on DS":>11s}{"raw":>11s}{"LZSS":>11s}'
          f'{"deflate":>11s}{"LZMA":>11s}')
    total = [0, 0, 0, 0, 0]
    for name, blobs, ds in classes(rom, first, last):
        row = (ds,) + sizes(blobs)
        total = [t + r for t, r in zip(total, row)]
        print(f'{name:26s}{len(blobs):6d}' + ''.join(f'{v:11d}' for v in row))
    print(f'{"total":26s}{"":6s}' + ''.join(f'{v:11d}' for v in total))
    print(f'{"of a 4,194,304-byte ROM":26s}{"":6s}'
          + ''.join(f'{100.0 * v / 4194304:10.1f}%' for v in total))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

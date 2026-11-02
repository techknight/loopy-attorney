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
import aa_pack_util
import aa_script
from aa_arc import Archive
from aa_facts import facts
from aa_mes import Script
from aa_sdat import Sdat
from aa_rom import Rom, RomError

# Addresses in the USA ROM's ARM9 (notes: gfx_formats.md).
# The tables' addresses are per image (tools/aa_facts.py); what they hold:
#   VARIANT_TABLE    pictures: (offset, size) per English variant
#   SLOT_TABLE       704 x (u16 pair, u16 header offset)
SLOT_COUNT = 704
#   ANIM_TABLE       184 x 0x18-byte records, by animation ID
ANIM_COUNT = 184
#   ANIM_VARIANTS    27 x 0x18-byte English variant records
ANIM_VARIANT_COUNT = 27
PAIR_ARCHIVE = 0x02202220       # /data.bin: 281 pairs of raw blobs
# Court-record items (sub_02030A3C): a table of 0x18-byte records by item
# number -- u16 icon, u16 -, u16 small block (English), u16 large block --
# and the English resources in /data.bin.
#   ITEM_TABLE       0x18-byte records by item number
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
# Re-checked without the address filter (see CODE_EFFECTS below for why it
# is rough): of the loader's 76 call sites, 32 are below the boundary, 43
# are reachable only through a dispatch table, and the one remaining -- in
# sub_0206B480, part of the chain -- passes its ID in a register, so it was
# never a candidate for this list.  Nothing is missing.
# The bound is still a bound, and 0xDA and 0xDB were the case it was
# written for: they are the **GBA cartridge** screens the title menus load
# (notes: archive.md) -- "a Gyakuten Saiban Game Boy Advance cartridge has
# been recognised", and the offer to unlock every episode.  sub_020685C8
# looks for maker "08" and game code "ASBJ" in the second slot, and the
# Loopy has no second slot, so nothing the port does can reach them.
# **Dropped with the user's sign-off, 2026-09-21 (decision D10), worth
# 55,040 packed** -- see DIFFERENCES.md.  They are listed here, commented
# out, so the next reader knows they were considered rather than missed.
# 0x2F, the CAPCOM / Licensed by Nintendo logo, is game state 0's
# (state_00's sub-state 4, 0x0201A784; notes\docs\title.md): the sweep
# above missed it, and the port shows it at power-on as the DS does.
# 0xCE-0xD1 and 0xE3 are the episode select's top screen (0x0204ABF0
# loads 0xCD + n for a finished case n and 0xE3, the courthouse, for the
# one in play; 0xD2 is the fifth case's): carried at sixteen colours,
# decision D23 option E (the user, 2026-09-30; tools/aa_pack_util.py).
TITLE_ART_PICTURES = (0xCE, 0xCF, 0xD0, 0xD1, 0xE3)
GENERAL_PICTURES = (0x01, 0x0C, 0x2F, 0x43, 0x48, 0x6F, 0x70, 0x74, 0xF1) + TITLE_ART_PICTURES
GBA_CARTRIDGE_PICTURES = (0xDA, 0xDB)
# Objects the general code creates by constant animation ID (the call sites
# of sub_02022328, the tail call into sub_020221AC, below 0x02068000).  Six
# more call sites take their ID at run time and are not covered here.
# Re-checked the same way: of 48 call sites, 28 are below the boundary and
# all 20 above it are reachable only through a dispatch table.  Nothing is
# missing.
GENERAL_OBJECTS = (0x01, 0x02, 0x04, 0x0B, 0x0C, 0x15, 0x18, 0x19, 0x3E, 0x44,
                   0x45, 0x46, 0x47, 0x4E, 0x4F)
# A character's companion object -- NOT counted, and the reason is worth
# keeping because it was briefly counted by mistake.
#
# sub_02022F18, reached from sub_02022338 (the character path opcode 1E
# uses), takes the character's record and maps a field through a switch
# onto the IDs below, then creates that object; sub_02023044 is the query
# form and sub_02022EC8 the same for another character.  Because the IDs
# are computed, they never appear as a constant argument, so the list
# above could not have found them -- which made them look like weight the
# census had missed.
#
# They are not.  Each is gated on the character's byte at +0x12: 0x2E for
# sub_02022F18, 0x32 for sub_02022EC8.  Those two characters are **the
# only ones with a second object and neither is in cases 1-4** (the
# finding behind src/aa_anim.c, commit e2bf2f4), so nothing in this port
# ever creates one.  Three sprite pairs -- 203, 204, 205, 8,783 packed --
# hang off them and stay out of the total.
COMPANION_OBJECTS = (0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24,
                     0x25, 0x26)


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


def icon_items(script, sections):
    """-> the items opcode 13's icon window shows (arg1's low byte, the
    item; its high byte is the window's style).  Most are also added to
    the record, but not all: four in cases 1-4 are shown and never
    added (0x29, 0x46, 0x66, 0x6B), and the window has nothing to draw
    unless their art is carried as well."""
    items = set()
    for s in sections:
        msgs, _ = script.section(s)
        for i in msgs:
            for _off, op, a in aa_script.decode(msgs[i])[0]:
                if op == 0x13:
                    items.add(a[0] & 0xFF)
    return items


# The court record's Check (touch state 0C, mode 4, sub_020905B8): an
# item whose row at ITEM_TABLE has a +0xA opens a full-screen picture on
# A, and a paged one turns through the rows that follow the first *other*
# row with the same picture (0x02090D3C's walk of the 0x42 rows). Twelve
# items of cases 1-4 have one; six of their pictures -- the two paged
# sets' pages -- are named nowhere else.
CHECK_ROWS = 0x42
CHECK_ROW = 12


def check_pictures(rom, items):
    """-> the picture IDs the Check shows for `items`, as the code walks
    the table."""
    arm9, base = rom.arm9(), rom.arm9_base
    f = facts(rom)
    table, item_table = f['CHECK_TABLE'], f['ITEM_TABLE']

    def row(n):
        return struct.unpack_from('<3I', arm9, table + n * CHECK_ROW - base)

    out = set()
    for item in sorted(items):
        idx = struct.unpack_from('<H', arm9, item_table + item * 0x18 + 0xA - base)[0]
        if idx == 0:
            continue
        picture, pages, _kind = row(idx)
        out.add(picture)
        if pages:
            base_row = CHECK_ROWS
            for n in range(CHECK_ROWS):
                if n != idx and row(n)[0] == picture:
                    base_row = n
                    break
            for p in range(pages):
                if base_row + p < CHECK_ROWS:
                    out.add(row(base_row + p)[0])
    return out


def item_blobs(rom, data, items):
    """-> [raw icon records and unpacked blocks], size as on the DS."""
    arm9, base = rom.arm9(), rom.arm9_base
    large, small = Archive(data, ITEM_LARGE), Archive(data, ITEM_SMALL)
    icons, larges, smalls = set(), set(), set()
    for i in items:
        icon, _, sm, lg = struct.unpack_from('<4H', arm9,
                                             facts(rom)['ITEM_TABLE'] + 0x18 * i - base)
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
    """-> [each picture **as the cartridge stores it**], DS-packed total.

    **This used to hand back the DS's own form** -- a 256-colour palette
    and 8bpp pixels, straight out of the archive -- and the budget
    deflated that. The cartridge stores something else: every 8bpp
    picture re-quantised to PAL_COLOURS in the hardware's five-bit space
    and re-indexed from PAL_BASE (decisions D11 and D15), which is both a
    smaller palette and a picture that deflates better.

    So the budget was charging for pictures the port does not carry, by
    **140,626 bytes** over the 91 it had baked, and every decision taken
    against the spare -- D17's especially -- was taken against a number
    that was too small. `aa_pack_util.bake` is now the one answer to
    "what does this picture cost", shared with tools/aa_pack_gen.py.

    A picture the bake has no place for is skipped rather than charged in
    the DS's form: the cartridge does not carry it either.
    """
    arm9, base = rom.arm9(), rom.arm9_base
    recs = aa_gfx.picture_records(rom)
    out, packed = [], 0
    for i in sorted(ids):
        if i >= len(recs) or not recs[i][0]:
            continue
        off, size, _flags, variant = recs[i]
        if variant != aa_gfx.NO_VARIANT:
            off, size = struct.unpack_from(
                '<2I', arm9, facts(rom)['VARIANT_TABLE'] + 8 * variant - base)
        baked = aa_pack_util.bake(rom, data, recs[i], picture=i)
        if baked is None:
            continue                    # no place for it, so no charge
        packed += size
        out.append(baked[0])
    return out, packed


def pair_numbers(rom, slots, objects):
    """-> the sprite pairs behind character slots and object animation IDs
    (the English variant record where an object has one)."""
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)
    slot = [struct.unpack_from('<2H', arm9, at['SLOT_TABLE'] + 4 * i - base)
            for i in range(SLOT_COUNT)]
    pairs = {slot[s][0] for s in slots if s < SLOT_COUNT}
    for i in objects:
        if i >= ANIM_COUNT:
            continue
        rec = struct.unpack_from('<6I', arm9, at['ANIM_TABLE'] + 0x18 * i - base)
        if rec[5] != 0xFFFF and rec[5] < ANIM_VARIANT_COUNT:
            rec = struct.unpack_from('<6I', arm9,
                                     at['ANIM_VARIANTS'] + 0x18 * rec[5] - base)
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


# The choice screen's buttons (notes: archive.md). Touch state 3's set-up,
# sub_0203A7DC, looks the current part and message up in a 200-record table
# and gets three button numbers from a second one; each numbers an entry of
# an archive of its own, English or Japanese, whose entries are LZ10 blocks
# unpacking to a fixed 0x10B4 bytes: the five-word container header every
# picture in the tail carries, 0x1000 of 4-bit pixels -- 256 x 32, plain
# rows, not tiles -- and five palettes. The text on them is drawn into the
# image: it is nowhere else in the ROM.
# CHOICE_RECORDS (200 x 6: part, message, and a byte) and CHOICE_BUTTONS
# (200 x 3 x u16, the English numbers) are per image, in tools/aa_facts.py.
# sub_0203A7DC picks the archive by the language byte: 1 (English) takes
# this one, anything else the Japanese one at 0x025CF5E4 (347 entries).
CHOICE_ARCHIVE = 0x0263BF4C     # /data.bin, English, 351 entries
CHOICE_TILES = 0x14             # where the tiles start inside an entry
CHOICE_TILE_BYTES = 0x1000      # 256 x 32 at 4 bits; the rest is palettes
CHOICE_COUNT = 200
NO_BUTTON = 0xFFFF
CASES_1_TO_4_PARTS = 0x10       # the part byte, globals + 0x69


def choice_blobs(rom, data):
    """-> ([unpacked buttons], size as the DS stores them) for cases 1-4."""
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)
    entries = struct.unpack_from('<I', data, CHOICE_ARCHIVE)[0]
    want = set()
    for i in range(CHOICE_COUNT):
        part = arm9[at['CHOICE_RECORDS'] - base + 6 * i]
        if part > CASES_1_TO_4_PARTS:       # 0xFF is an empty record
            continue
        for b in struct.unpack_from('<3H', arm9, at['CHOICE_BUTTONS'] - base + 6 * i):
            if b != NO_BUTTON and b < entries:
                want.add(b)
    # What the port stores is not what the DS stores. Every button carries
    # the same palette and a header the port has no use for, so it keeps the
    # distinct tile blocks and one palette: the same pixels, fewer bytes.
    tiles, palette, ds = {}, None, 0
    for b in sorted(want):
        off, size = struct.unpack_from('<2I', data, CHOICE_ARCHIVE + 4 + 8 * b)
        u = aa_codec.decode(data[CHOICE_ARCHIVE + off:CHOICE_ARCHIVE + off + size])
        ds += size
        tiles.setdefault(u[CHOICE_TILES:CHOICE_TILES + CHOICE_TILE_BYTES], None)
        if palette is None:
            palette = u[CHOICE_TILES + CHOICE_TILE_BYTES:]
    return list(tiles) + ([palette] if palette else []), ds


# The tail's pictures share a five-word container, which sub_02042CBC
# reads as
#     u8 format; u8 width; u8 height; u8 pad; u32 off1, len1, off2, len2
# -- block 1 the texels, block 2 the palettes.
#
# Those first three bytes are **a DS TEXIMAGE_PARAM in disguise**: the DS
# encodes a texture's size as log2(size / 8) in three bits each, which is
# why every picture in the tail is a power of two from 8 to 1024, and its
# format in three more.  So the whole tail is textures, and the DS release
# draws them with the 3D hardware -- specifically its *touch screen*: no
# part of the scene's path reaches a geometry routine, and ten of the 29
# touch states reach sixteen of them (notes: gfx_formats.md).  That also
# explains the palette alignments sub_02042CBC applies: 0x20 for sixteen
# colours, 0x200 for 256, 0x40 for A3I5's 32.
#
# Checked against every distinct header in the tail -- 21 of them, all
# explained -- and against the row strides measured from the texels.
CONTAINER_HEADER = 0x14
# Bits a texel by DS texture format.  5 (4x4-block compressed) and 0 (no
# texture) do not appear as containers; the game uses 3 almost throughout.
TEXTURE_BITS = {1: 8, 2: 2, 3: 4, 4: 8, 6: 8, 7: 16}


def container(blob, at=0):
    """-> (format, width, height, bits, texels, palettes) of one container."""
    head, off1, len1, off2, len2 = struct.unpack_from('<5I', blob, at)
    fmt = head & 0xFF
    return (fmt, 8 << ((head >> 8) & 0xFF), 8 << ((head >> 16) & 0xFF),
            TEXTURE_BITS.get(fmt, 4),
            bytes(blob[at + off1:at + off1 + len1]),
            bytes(blob[at + off2:at + off2 + len2]))


# Two touch-screen states in the main code draw the investigation's menus
# from plain arrays of those containers at the head of the tail's last
# region, each stored twice, English then Japanese:
#
#   sub_0205548C  "Talk"  188 topic labels   ("Your name", "The DL6
#                         Incident"): English 0x02726F58, Japanese
#                         0x026C0B28, stride 0x8B4, 128 x 32 at 4 bits.
#   sub_020569FC  "Move"   28 place labels   ("Gourd Lake Woods"): English
#                         0x026B1778, Japanese 0x026A23C8, same stride; and
#                         29 thumbnails of the places, English 0x02804FCC,
#                         Japanese 0x0278D388, stride 0x4214, 128 x 128 at
#                         8 bits; and three fixed pictures the screen always
#                         wants, named thumb1d/e/f in the ROM's own strings.
#
# Both screens pick English when the language byte is 1 -- and both, like
# the choice buttons, load the *other* address first, so the branch reads
# the opposite way round to its test (sub_0205548C at 0x020564xx,
# sub_020569FC at 0x020579xx).
#
# Which of them cases 1-4 reach is countable, from two places:
#
#   topics: each investigation section installs its own Talk table with
#           sec01_a and its siblings (facts: TALK_TABLES), 0x14-byte records
#           ending in a 0xFF first byte, and bytes 4..7 of a record are the
#           four topic numbers.  Opcode 37 only flips a record's flag at
#           byte 3, so it can enable a topic but never name a new one.
#   places: opcode 33 is `33 part, a, b, c, d` (sub_020296DC), and its four
#           bytes are exactly what the Move screen shows.
TALK_LABELS = (0x02726F58, 0x8B4)               # base, stride (English)
MOVE_LABELS = (0x026B1778, 0x8B4)
MOVE_THUMBS = (0x02804FCC, 0x4214)
MOVE_FIXED = (0x0287CC10, 0x0287EC44, 0x02880C78)       # thumb1d, e, f
TALK_RECORD = 0x14
TALK_END = 0xFF                 # a record whose first byte is this ends it
# A place's thumbnail is not always its own: sub_020569FC swaps in another
# once the story has moved on (place 0 -> 6, place 3 -> 0x1B, place 0x11 ->
# 0x1C), and shifts the index down by one above 0x15.  Cases 1-4 never
# reach 0x15, so only the three alternates are added.
MOVE_ALTERNATES = (6, 0x1B, 0x1C)


def talk_topics(rom):
    """-> the topic numbers the eight investigation sections offer."""
    arm9, base = rom.arm9(), rom.arm9_base
    out = set()
    for table in facts(rom)['TALK_TABLES']:
        i = table - base
        while arm9[i] != TALK_END:
            out.update(t for t in arm9[i + 4:i + 8] if t != 0xFF)
            i += TALK_RECORD
    return out


def move_places(script, sections, rom=None):
    """-> the place numbers the Move screen can show over those sections.

    Two sources, and the second was missed for two days: opcode 33
    (`33 part, a, b, c, d`, sub_020296DC) writes four places into the
    list the screen shows, **and the screen itself builds the list from
    the room table's exits** (sub_02057968, src/aa_move.c): each exit's
    room index folded by sub_0205798C is the label's and the thumbnail's
    number. Section 1's second room is label 1, "Office" -- the first
    place the game ever offers -- and no script opcode names it, so a
    census of opcode 33 alone left it out of the pack (2026-09-22). With
    `rom` the room tables are walked too (tools/aa_room_gen.py).
    """
    out = set()
    for s in sections:
        msgs, _ = script.section(s)
        for i in msgs:
            for _off, op, a in aa_script.decode(msgs[i])[0]:
                if op == 0x33:
                    out.update(v & 0xFF for v in a[1:5] if (v & 0xFF) != 0xFF)
    if rom is not None:
        out |= move_places_of_rooms(rom, sections)
    return out


def move_places_of_rooms(rom, sections):
    """-> the folded exits of every room those sections' tables hold."""
    import aa_room_gen
    tables, _order, secs = aa_room_gen.walk_sections(rom)
    out = set()
    for sec, (at, _start, _talk) in secs.items():
        if sec not in sections:
            continue
        for room in tables[at][0]:
            if room is None:
                continue
            for e in room[1]:
                if e != 0xFF:
                    out.add(e if e < aa_room_gen.FOLD_HOLE else e - 1)
    return out


# **The thumbnails' sixteen colours, chosen well** (the user, perf11: "a
# pretty awful thumbnail for Fey & Co."). The first converter took the
# median cut of the *distinct* palette entries -- unweighted by how many
# pixels use each, and counting the green key the DS fills the texture's
# unseen rows with, which took one of the sixteen in 17 of the 29 -- and
# the draw skipped index 0 as transparent though nothing on the DS is, so
# up to 60% of a picture was never drawn. Now: k-means over the colours
# of the **visible rows only**, each weighted by its pixel count, in
# OKLab (a perceptual space), snapped to the Loopy's five bits a
# channel; seeded, so a build is reproducible. The mean error against
# the DS's 8 bits roughly halves (measured 2026-09-27, 4.6 -> 2.5 dE x
# 100 over the 29).
_VISIBLE_ROWS = 94              # records 0x76.. are 126 x 94 of the 128


def _lin(c):
    c /= 31.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def _unlin(c):
    c = 12.92 * c if c <= 0.0031308 else 1.055 * (c ** (1 / 2.4)) - 0.055
    return max(0.0, min(31.0, c * 31.0))


def _oklab(rgb):
    r, g, b = (_lin(x) for x in rgb)
    lv = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b
    mv = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b
    sv = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b
    lv, mv, sv = (x ** (1 / 3) for x in (lv, mv, sv))
    return (0.2104542553 * lv + 0.7936177850 * mv - 0.0040720468 * sv,
            1.9779984951 * lv - 2.4285922050 * mv + 0.4505937099 * sv,
            0.0259040371 * lv + 0.7827717662 * mv - 0.8086757660 * sv)


def _from_oklab(lab):
    L, a, b = lab
    lv = (L + 0.3963377774 * a + 0.2158037573 * b) ** 3
    mv = (L - 0.1055613458 * a - 0.0638541728 * b) ** 3
    sv = (L - 0.0894841775 * a - 1.2914855480 * b) ** 3
    r = 4.0767416621 * lv - 3.3077115913 * mv + 0.2309699292 * sv
    g = -1.2684380046 * lv + 2.6097574011 * mv - 0.3413193965 * sv
    bb = -0.0041960863 * lv - 0.7034186147 * mv + 1.7076147010 * sv
    return tuple(int(round(_unlin(max(0.0, x)))) for x in (r, g, bb))


def _d2(p, q):
    return (p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 + (p[2] - q[2]) ** 2


def _kmeans(hist, k, iters=30, restarts=4):
    """hist {5-bit rgb: count} -> up to k 5-bit colours."""
    import random
    cols = sorted(hist)
    if len(cols) <= k:
        return cols
    labs = [_oklab(c) for c in cols]
    w = [hist[c] for c in cols]
    best = None
    for rs in range(restarts):
        rnd = random.Random(1000 + rs)
        cent = [labs[rnd.choices(range(len(cols)), weights=w)[0]]]
        dist = [_d2(p, cent[0]) for p in labs]
        while len(cent) < k:
            ws = [dist[i] * w[i] for i in range(len(cols))]
            if sum(ws) == 0:
                break
            j = rnd.choices(range(len(cols)), weights=ws)[0]
            cent.append(labs[j])
            dist = [min(dist[i], _d2(labs[i], labs[j])) for i in range(len(cols))]
        for _ in range(iters):
            acc = [[0.0, 0.0, 0.0, 0.0] for _ in cent]
            for p, ww in zip(labs, w):
                j = min(range(len(cent)), key=lambda j: _d2(p, cent[j]))
                acc[j][0] += p[0] * ww
                acc[j][1] += p[1] * ww
                acc[j][2] += p[2] * ww
                acc[j][3] += ww
            new = [(a[0] / a[3], a[1] / a[3], a[2] / a[3]) if a[3] else cent[i]
                   for i, a in enumerate(acc)]
            if new == cent:
                break
            cent = new
        pal = []
        for c in cent:
            q = _from_oklab(c)
            if q not in pal:
                pal.append(q)
        err = sum(ww * min(_d2(p, _oklab(q)) for q in pal) for p, ww in zip(labs, w))
        if best is None or err < best[0]:
            best = (err, pal)
    return best[1]


def _to_four_bits(width, height, texels, palette):
    """-> (pixels, palette) for one 8-bit picture re-quantised to sixteen.

    The Move screen's thumbnails are the only 8-bit pictures in the game,
    and the port takes them at 4 bits (decision D10, signed off
    2026-09-21; DIFFERENCES.md).  The saving is counted here rather than
    remembered as a number, so it moves if the counting does.

    Palette entries are the DS's 16-bit BGR555, little-endian.
    """
    entries = [struct.unpack_from('<H', palette, 2 * i)[0]
               for i in range(len(palette) // 2)]
    rgb = [((e & 0x1F), ((e >> 5) & 0x1F), ((e >> 10) & 0x1F)) for e in entries]

    # Size from the texels themselves rather than from width x height.
    #
    # **This clamp was added for the wrong reason and is kept for a
    # right one.** It went in because the three fixed thumbnails looked
    # like they stored "fewer bytes than their header implies"; they do
    # not -- they are **format 3, 4 bits**, and 8,192 bytes is exactly a
    # 128 x 128 at that depth. The header was right and this function was
    # being handed something it should never have seen; the caller checks
    # the depth now.
    #
    # It stays because a clamp is still the honest thing for a function
    # that takes a width, a height and a buffer and cannot assume they
    # agree.
    count = min(len(texels), width * height)
    used = sorted(set(texels[:count]))
    seen = min(count, width * min(height, _VISIBLE_ROWS))
    hist = {}
    for i in texels[:seen]:
        c = rgb[i] if i < len(rgb) else (0, 0, 0)
        hist[c] = hist.get(c, 0) + 1
    chosen = _kmeans(hist, 16)
    chosen_lab = [_oklab(c) for c in chosen]

    # Nearest chosen colour (in OKLab) for every original index, then two
    # pixels a byte. Every index is a colour: the draw has no transparent.
    nearest = {}
    for i in used:
        lab = _oklab(rgb[i] if i < len(rgb) else (0, 0, 0))
        nearest[i] = min(range(len(chosen)), key=lambda k: _d2(lab, chosen_lab[k]))
    packed = bytearray((count + 1) // 2)
    for p in range(count):
        v = nearest.get(texels[p], 0) & 0xF
        if p % 2 == 0:
            packed[p // 2] = v
        else:
            packed[p // 2] |= v << 4
    pal = bytearray()
    for r, g, b in chosen:
        pal += struct.pack('<H', (b << 10) | (g << 5) | r)
    return bytes(packed), bytes(pal)


def _entries(data, where, numbers, four_bit=False):
    """-> the distinct pixel blocks and palettes of some array entries."""
    base, stride = where
    pixels, palettes = {}, {}
    for n in sorted(numbers):
        _k, w, h, _b, px, pal = container(data, base + n * stride)
        if four_bit:
            px, pal = _to_four_bits(w, h, px, pal)
        pixels.setdefault(px, None)
        palettes.setdefault(pal, None)
    return list(pixels) + list(palettes)


def investigation_blobs(rom, data, script, sections):
    """-> ([Talk blobs], [Move blobs]) for those script sections."""
    talk = _entries(data, TALK_LABELS, talk_topics(rom))
    places = move_places(script, sections, rom)
    move = _entries(data, MOVE_LABELS, places)
    # The thumbnails, and only the thumbnails, go to 4 bits: decision D10,
    # signed off 2026-09-21.  DIFFERENCES.md carries the entry.
    move += _entries(data, MOVE_THUMBS, places | set(MOVE_ALTERNATES),
                     four_bit=True)
    # **The three fixed thumbnails are ALREADY 4 bits**, and converting
    # them was wrong. Their containers are format 3 where the table's are
    # format 4 -- 8,192 texel bytes for 128 x 128 and a 32-byte palette,
    # against the table's 16,384 and 512. So they store exactly what a
    # 4bpp picture needs, and the note that used to stand here about them
    # storing "fewer bytes than their header implies" was a misreading of
    # a header that was right all along.
    #
    # What the conversion did: read 8,192 bytes as 8-bit indices,
    # quantise that, and emit 4,096 -- a quarter-size picture, and about
    # 12 KB under-counted across the three. Harmless to a budget and
    # fatal to a screen (found 2026-09-22, baking them for real).
    for a in MOVE_FIXED:
        _k, w, h, bits, px, pal = container(data, a)
        if bits != 4:
            px, pal = _to_four_bits(w, h, px, pal)
        move += [px, pal]
    return talk, move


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
        rom, data, (set(GENERAL_PICTURES) | check_pictures(rom, items)) - pictures)
    named_pairs = pair_numbers(rom, slots, objects)
    prs = pair_blobs(data, named_pairs)
    code_prs = pair_blobs(data, pair_numbers(rom, (), GENERAL_OBJECTS)
                          - named_pairs)
    its, its_ds = item_blobs(rom, data, items)
    buttons, buttons_ds = choice_blobs(rom, data)
    talk, move = investigation_blobs(rom, data, script, sections)
    text = [script.raw(s) for s in sections]
    text_ds = sum(len(script.arc.entry(2 * s + script.language))
                  for s in sections)
    return [('pictures', pics, pics_ds),
            ('pictures from code', code_pics, code_pics_ds),
            ('sprite pairs', prs, sum(len(b) for b in prs)),
            ('sprite pairs from code', code_prs,
             sum(len(b) for b in code_prs)),
            ('court-record graphics', its, its_ds),
            ('choice buttons', buttons, buttons_ds),
            ('talk topics', talk,
             TALK_LABELS[1] * len(talk_topics(rom))),
            ('move screen', move,
             (MOVE_LABELS[1] + MOVE_THUMBS[1]) * len(move_places(script, sections, rom))
             + MOVE_THUMBS[1] * len(MOVE_ALTERNATES)
             + 0x2034 * len(MOVE_FIXED)),
            ('script sections', text, text_ds)]


# The English voice clips: six effect numbers become SDAT sequences of their
# own when the language byte is 1 (sub_020258F4; notes: sound_cmd.md).
VOICE_CLIPS = {0x37: 405, 0x38: 403, 0x39: 402, 0x41: 404, 0x47: 401, 0x51: 400}
# The one track no script names: state 3's ending sub-state (0x0202F128)
# starts it through sub_02025874 when a part of a case is over.
CODE_TRACKS = (0x10,)
# Effects the game's own code fires, from the constant arguments at
# sub_020258F4's call sites below 0x02068000.  That cut-off is rougher than
# it looks -- above it is the DS port's added code, which holds the fifth
# case's scene modules but *also* shared infrastructure the main code
# branches into 85 times -- so the list was re-checked without it: of
# sub_020258F4's 194 call sites, 120 are below the boundary and the other
# 74 are all in routines nothing reaches except through a dispatch table,
# which is the fifth case's scene code.  **None** is in a routine the main
# code calls directly or transitively by BL.  So the list is complete for
# cases 1-4, and now for a reason rather than by luck.
CODE_EFFECTS = (0x0E, 0x0F, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x31, 0x33,
                0x36, 0x37, 0x3A, 0x40, 0x44, 0x47, 0x4C, 0x51, 0x53, 0x56,
                0x66, 0x6F)


def sound(rom):
    """-> (tracks, effects) cases 1-4 can make, each a sorted list of IDs.

    Three sources: the scripts (opcodes 05 and 06), the animation frames a
    character or object plays (a frame record whose flag bit 1 is set fires
    its effect number), and the game's own code.
    """
    import aa_anim

    script = Script(rom.file('/mes_all.bin'))
    data = rom.file('/data.bin')
    tracks, effects = set(CODE_TRACKS), set(CODE_EFFECTS)
    slots, objects = set(), set()
    for s in range(CASES_1_TO_4[0], CASES_1_TO_4[1] + 1):
        msgs, _ = script.section(s)
        for i in msgs:
            for _off, op, a in aa_script.decode(msgs[i])[0]:
                if op == 0x06 and a[1] & 1:
                    effects.add(a[0])
                elif op == 0x05 and a[0] != 0xFF:
                    tracks.add(a[0])
                elif op == 0x1E:
                    slots.update(a[1:3])
                elif op == 0x2F and a[1]:
                    objects.add(a[0])

    table = aa_anim.slots(rom)
    records = aa_anim.records(rom)
    for i in list(objects) + list(GENERAL_OBJECTS):
        if i < len(records):
            slots.add(records[i][0])
    arc = Archive(data, PAIR_ARCHIVE)
    for slot in sorted(slots):
        if slot >= len(table):
            continue
        pair, header = table[slot]
        if 2 * pair + 1 >= len(arc):
            continue
        for _layout, _dur, flags, effect, _cue in aa_anim.frames(
                arc.entry(2 * pair + 1), header)[0]:
            if flags & 2:
                effects.add(effect)
    return sorted(tracks), sorted(effects)


def sound_sources(rom):
    """-> (effects, cues, flag_bits): every effect cases 1-4 can make, by
    source.

    effects: {id: {'script': firings, 'sections': {section}, 'code': bool,
    'frames': [(who, slot, frame, uses)]}}, where who is 'char 0xNN'
    (opcode 1E's character) or 'object 0xNN' (opcode 2F's animation) and
    uses how many times the script puts that slot up. cues: {cue value:
    frames} and flag_bits: {bit: frames}, over every frame of every slot
    the script can put up.
    """
    import aa_anim

    script = Script(rom.file('/mes_all.bin'))
    data = rom.file('/data.bin')
    effects = {}

    def entry(e):
        return effects.setdefault(e, {'script': 0, 'sections': set(),
                                      'code': False, 'frames': []})

    for e in CODE_EFFECTS:
        entry(e)['code'] = True
    users = {}                  # slot -> {who: uses}
    records = aa_anim.records(rom)
    for s in range(CASES_1_TO_4[0], CASES_1_TO_4[1] + 1):
        msgs, _ = script.section(s)
        for i in msgs:
            for _off, op, a in aa_script.decode(msgs[i])[0]:
                if op == 0x06 and a[1] & 1:
                    entry(a[0])['script'] += 1
                    entry(a[0])['sections'].add(s)
                elif op == 0x1E:
                    for slot in a[1:3]:
                        who = users.setdefault(slot, {})
                        who[f'char 0x{a[0]:02X}'] = who.get(f'char 0x{a[0]:02X}', 0) + 1
                elif op == 0x2F and a[1] and a[0] < len(records):
                    slot = records[a[0]][0]
                    who = users.setdefault(slot, {})
                    who[f'object 0x{a[0]:02X}'] = who.get(f'object 0x{a[0]:02X}', 0) + 1
    for i in GENERAL_OBJECTS:
        if i < len(records):
            users.setdefault(records[i][0], {}).setdefault(f'object 0x{i:02X}', 0)

    table = aa_anim.slots(rom)
    arc = Archive(data, PAIR_ARCHIVE)
    cues, flag_bits = {}, {}
    for slot, who in sorted(users.items()):
        if slot >= len(table):
            continue
        pair, header = table[slot]
        if 2 * pair + 1 >= len(arc):
            continue
        for n, (_layout, _dur, flags, effect, cue) in enumerate(aa_anim.frames(
                arc.entry(2 * pair + 1), header)[0]):
            for b in range(8):
                if flags & (1 << b):
                    flag_bits[b] = flag_bits.get(b, 0) + 1
            if flags & 4:
                cues[cue] = cues.get(cue, 0) + 1
            if flags & 2:
                for w, uses in who.items():
                    entry(effect)['frames'].append((w, slot, n, uses))
    return effects, cues, flag_bits


def sounds_report(rom):
    effects, cues, flag_bits = sound_sources(rom)
    print('effect  script  code  frames (who, slot, frame, the slot\'s uses)')
    for e in sorted(effects):
        v = effects[e]
        fr = ', '.join(f'{w} {s:#05x} f{n} x{u}' for w, s, n, u in v['frames'])
        secs = (' s' + ','.join(str(s) for s in sorted(v['sections']))) if v['sections'] else ''
        print(f'0x{e:02X}    {v["script"]:6d}  {"yes" if v["code"] else "   "}  {fr}{secs}')
    print('frame cues (flag 4):', ' '.join(f'{c}:{n}' for c, n in sorted(cues.items())))
    print('frame flag bits:', ' '.join(f'bit{b}:{n}' for b, n in sorted(flag_bits.items())))
    return 0


def sound_report(rom):
    tracks, effects = sound(rom)
    sdat = Sdat(rom.file('/sound_data.sdat'))
    sizes = {n: sdat.file_size_of(s.file) for n, s in enumerate(sdat.seq) if s}
    music = sum(sizes.get(t, 0) for t in tracks)
    ids = [VOICE_CLIPS.get(e, e) for e in effects]
    fx = sum(sizes.get(i, 0) for i in ids)
    print(f'{len(tracks)} tracks: ' + ' '.join(f'{t:02X}' for t in tracks))
    print(f'  {music} bytes of sequence data on the DS')
    print(f'{len(effects)} effects: ' + ' '.join(f'{e:02X}' for e in effects))
    print(f'  {fx} bytes; the English voice clips are '
          + ' '.join(f'{e:02X}->{VOICE_CLIPS[e]}' for e in effects if e in VOICE_CLIPS))
    absent = [f'{i}' for i in ids if i not in sizes]
    if absent:
        print(f'  no sequence in the SDAT for: {" ".join(absent)}')
    print(f'{music + fx} bytes of DS sequence data in all. That is the source '
          f'material, not\nwhat the port will store: the Loopy plays notes '
          f'through the uPD937 and the\nmusic is re-baked for it (M7).')
    return 0


def main(argv):
    if argv[:1] == ['--sounds']:
        try:
            return sounds_report(Rom.open())
        except RomError as e:
            print(f'aa_census: {e}', file=sys.stderr)
            return 1
    if argv[:1] == ['--sound']:
        try:
            return sound_report(Rom.open())
        except RomError as e:
            print(f'aa_census: {e}', file=sys.stderr)
            return 1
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

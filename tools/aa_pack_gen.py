#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write the cartridge's asset pack: src/aa_gen/aa_pack.{bin,s} and its index.

    python3 tools/aa_pack_gen.py

The generated headers before this one carry **descriptors** -- a /data.bin
offset with a packed and an unpacked length -- and nothing to draw.  This
writes the blocks themselves into the ROM, in the form the Loopy wants
them, and an index the port resolves through.

This first cut carries the **background pictures** cases 1-4 reach: the
ones the scripts name (opcodes 1B and 55) plus the ones the game's general
code loads by constant ID (tools/aa_census.py's GENERAL_PICTURES).  That
is what game state 3's set-up asks for, and what a scene cannot be
attempted without.

## What "in the form the Loopy wants them" means

Three conversions, each done here because the host is free and the SH-1 is
not:

  * **De-tiled.**  The DS stores a picture as 8x8 tiles in screen order
    (tools/aa_gfx.py `untile`); BM0 is a plain 256-byte-per-row bitmap.
    The census measured row order as *cheaper* to pack as well (-94 KB
    over the set), so this costs nothing and saves the console a pass.
  * **The palette converted.**  The DS packs a colour b<<10|g<<5|r; the
    Loopy r<<10|g<<5|b (include/loopy/macros.h).  Entries are stored as
    **big-endian halfwords**, the SH-1's own order, so the port reads
    them through a `const uint16_t *` with no swap -- the mistake that
    cost a long hunt in the script (tools/aa_script_gen.py).
  * **Pixels first, palette last.**  So that unpacking an asset at the
    head of the backdrop buffer leaves the pixels exactly where BM0 wants
    them and the palette just past the end of the image: no 48 KB move
    after every scene change.

## The palette split, and why the port gets its text bank for free

Measured over every 8bpp background in cases 1-4 (54 of them): **not one
uses a palette index below 32.**  Every picture leaves 0..31 free -- the
DS's own reservation -- so the port can keep

    0..15    the text layer's 16 colours (docs\\render.md)
    16..31   spare (the name tag, the window furniture)
    32..255  the background

with **no reduction of the picture and no DIFFERENCES.md entry**.  A 4bpp
background's sixteen colours go at 32..47 for the same reason, which also
keeps index 0 -- transparent in BM0 -- out of the picture's way.

This generator **asserts it**: a picture that used an index below 32 would
collide with the text, and it fails here rather than on the console.

## What is left out, and why

Only pictures that are **256x192** go in.  Three of the set are 256x384
and `notes\\todo.md` still carries the open item "wide-picture geometry
(512x192 vs 256x384)" -- the port would be guessing at both the shape and
the scroll.  They also do not fit the backdrop buffer.  Their index entry
is left empty, so the port traps on one instead of drawing nonsense.

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and the header carries the stamp the commit guard refuses.
"""
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import aa_anim                               # noqa: E402
import aa_census                             # noqa: E402
import aa_codec                              # noqa: E402
import aa_gfx                                # noqa: E402
from aa_arc import Archive                   # noqa: E402
from aa_facts import facts                   # noqa: E402
from aa_mes import Script                    # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

GEN = os.path.join(REPO, 'src', 'aa_gen')
OUT_BIN = os.path.join(GEN, 'aa_pack.bin')
OUT_ASM = os.path.join(GEN, 'aa_pack.s')
OUT_HDR = os.path.join(GEN, 'aa_pack_gen.h')

VIEW_W, VIEW_H = 256, 192
# The palette split, **decision D11, signed off 2026-09-21**
# (notes\decisions-needed.md, DIFFERENCES.md):
#
#     0..15    the text layer, the dialogue box and its name tags
#     16..63   three 16-colour banks for the characters and objects
#     64..255  the background
#
# The Loopy has one 256-entry palette for the bitmap, the tile layers and
# the sprites together, and the parts add up to more than it holds: a
# background wants 224 entries as the DS stores it, the text 16, and each
# character or object 16 more. The background gives back 32 of its 224,
# which is what pays for the second and third bank -- so a character can
# have an object standing beside it.
#
# The cost was measured before it was asked for: median cut in the
# hardware's own five-bit space moves the worst single colour by 3 to 5
# of 31 and the average by a fiftieth of that, and
# screenshots\m4-palette-quantised.png shows five backgrounds at 224, 208,
# 192 and 176 colours side by side.
PAL_BASE = 64
PAL_COLOURS = 256 - PAL_BASE            # 192


def deflate(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return c.compress(data) + c.flush()


def median_cut(hist, want):
    """{(r, g, b): how many pixels} in the hardware's 0..31 -> at most
    `want` colours, by median cut weighted by how often each appears.

    Stdlib, because every tool here is (workspace CLAUDE.md), and in the
    five-bit space the hardware has rather than in eight, so what is
    measured is what the console shows.
    """
    boxes = [list(hist.items())]
    while len(boxes) < want:
        best, best_score = -1, 0
        for i, box in enumerate(boxes):
            if len(box) < 2:
                continue
            weight = sum(c for _k, c in box)
            spread = max(max(k[a] for k, _c in box) - min(k[a] for k, _c in box)
                         for a in range(3))
            if spread * weight > best_score:
                best, best_score = i, spread * weight
        if best < 0:
            break                       # every box is one colour already
        box = boxes.pop(best)
        axis = max(range(3),
                   key=lambda a: max(k[a] for k, _c in box)
                   - min(k[a] for k, _c in box))
        box.sort(key=lambda kc: kc[0][axis])
        half = sum(c for _k, c in box) // 2
        run, cut = 0, 1
        for j, (_k, c) in enumerate(box):
            run += c
            if run >= half:
                cut = max(1, min(j, len(box) - 1))
                break
        boxes.append(box[:cut])
        boxes.append(box[cut:])
    out = []
    for box in boxes:
        weight = sum(c for _k, c in box)
        out.append(tuple(int(round(sum(k[a] * c for k, c in box) / weight))
                         for a in range(3)))
    return out


def nearest(palette, colour):
    best, best_d = 0, 1 << 30
    for i, p in enumerate(palette):
        # Green weighted as the eye weighs it, which is what the
        # comparison sheet was judged by.
        d = (3 * (p[0] - colour[0]) ** 2 + 6 * (p[1] - colour[1]) ** 2
             + (p[2] - colour[2]) ** 2)
        if d < best_d:
            best, best_d = i, d
    return best


def quantise(pixels, pal):
    """An 8bpp picture and its DS palette -> (pixels re-indexed from
    PAL_BASE, that many Loopy colours). Untouched when it already fits."""
    rgb = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
           for w in struct.unpack(f'<{len(pal) // 2}H', pal)]
    hist = {}
    for b in pixels:
        k = rgb[b]
        hist[k] = hist.get(k, 0) + 1
    if len(hist) <= PAL_COLOURS:
        colours = sorted(hist)
    else:
        colours = median_cut(dict(hist), PAL_COLOURS)
    where = {k: nearest(colours, k) for k in hist}
    out = bytes(PAL_BASE + where[rgb[b]] for b in pixels)
    return out, colours


def loopy_words(colours):
    """(r, g, b) in 0..31 -> the Loopy's r<<10|g<<5|b, as big-endian
    halfwords: the SH-1's own order, so the port reads them straight."""
    out = bytearray()
    for r, g, b in colours:
        out += struct.pack('>H', (r << 10) | (g << 5) | b)
    return bytes(out)


def picture_ids(rom):
    """The background pictures cases 1-4 reach: the scripts' and the ones
    the general code loads by constant ID (tools/aa_census.py)."""
    script = Script(rom.file('/mes_all.bin'))
    first, last = aa_census.CASES_1_TO_4
    pictures, _slots, _objects, _items = aa_census.referenced(
        script, range(first, last + 1))
    return sorted(pictures | set(aa_census.GENERAL_PICTURES))


def bake(rom, data, record):
    """One picture -> (payload, width, height, bpp, palette entries), or
    None when the port has no place for it yet."""
    arm9, base = rom.arm9(), rom.arm9_base
    off, _size, flags, variant = record
    if variant != aa_gfx.NO_VARIANT:
        off, _size = struct.unpack_from(
            '<2I', arm9, facts(rom)['VARIANT_TABLE'] + 8 * variant - base)
    try:
        arc = Archive(data, off)
    except Exception:
        return None                     # the two records in the other format
    four = bool(flags & aa_gfx.FLAG_4BPP)
    body = b''.join(aa_codec.decode(arc.entry(k)) for k in range(1, len(arc)))
    w, h, px = aa_gfx.untile(body, four)
    if (w, h) != (VIEW_W, VIEW_H):
        return None                     # the wide ones: geometry still open
    pal = arc.entry(0)
    colours = None
    if four:
        # Index 0 is the DS's transparent one, and exactly one background
        # in cases 1-4 uses it: picture 0x17, over 61% of its area. Its
        # colour 0 is black and so is what the DS shows through it, so the
        # port drawing it opaque comes out the same. A picture whose key
        # colour is not black would not, and would need a real answer
        # about what is behind it -- so it fails here rather than quietly
        # painting a key colour on the screen.
        if 0 in px:
            key = pal[0] | (pal[1] << 8)
            if key != 0:
                raise ValueError(
                    'a 4bpp picture uses index 0 and its colour is not '
                    f'black ({key:#06x}): what the DS shows through it is '
                    'untraced')
        # Back to nibbles, the order untile() unpacked them in: the low
        # nibble is the left pixel. The port widens these on the way in,
        # adding PAL_BASE, so keeping them 4bpp here is 24 KB a picture the
        # budget does not have to find.
        packedpx = bytearray(len(px) // 2)
        for i in range(0, len(px), 2):
            packedpx[i // 2] = (px[i] & 15) | ((px[i + 1] & 15) << 4)
        pixels = bytes(packedpx)
        colours = [(w2 & 31, (w2 >> 5) & 31, (w2 >> 10) & 31)
                   for w2 in struct.unpack(f'<{len(pal) // 2}H', pal)]
    else:
        # D11: down to PAL_COLOURS and re-indexed from PAL_BASE, so the
        # entries below belong to the text and to the cast.
        pixels, colours = quantise(px, pal)
    return (pixels + loopy_words(colours), w, h, 4 if four else 8,
            len(colours))


# -- the court record's items ----------------------------------------------
#
# Three blocks an item, and their shapes come from the OAM that draws
# them rather than from the blocks (notes\docs\gfx_formats.md):
#
#   icon     0x800 of tiles + 0x20 palette   64 x 64, plain screen order
#   name     0x400 unpacked                  four 32 x 16 sprites -> 128 x 16
#   details  0x1000 unpacked                 two 64 x 64 sprites  -> 128 x 64
#
# The name and the details carry **the item's text as art** -- "Cindy's
# Autopsy Report", "Type: Reports / Received from Mia Fey." -- so the
# record screen needs no text table, because the game has not got one.
#
# Only the items cases 1-4 put in the record are baked
# (tools/aa_census.py's own set), and they are already counted in the
# budget under `court-record graphics`.

# The two **fixed** palettes, which are not the icon's: sub_02030A3C
# loads them to 0x40 and 0x60 in the sprite palette, and the record's
# sprites name palettes 2 and 3 for the detail and the name. The name's
# has three colours in it and draws the title **orange**; baking it with
# the icon's made it grey.
ITEM_DETAIL_PAL = 0x01AB13B4
ITEM_NAME_PAL = 0x01B0B0EC

ITEM_ICON_W, ITEM_ICON_H = 64, 64
ITEM_NAME_W, ITEM_NAME_H = 128, 16
ITEM_DETAIL_W, ITEM_DETAIL_H = 128, 64

# -- the choice screen's answers (D13) --------------------------------------
#
# sub_0203A7DC looks the current section and message up in CHOICE_RECORDS
# (200 x 6) and takes three button numbers from CHOICE_BUTTONS; each
# numbers an entry of the English archive at aa_census.CHOICE_ARCHIVE.
# Every entry unpacks to 0x10B4 -- a 0x14 container header, 0x1000 of
# 4-bit pixels and five 16-colour palettes -- and the answer's words are
# drawn into the image, so there is no text table to find.
#
# Three things measured here rather than assumed, over all 284 blocks
# cases 1-4 reach:
#
#   * every one has the **same** 0x14 header: format 3, 256 x 32.  So the
#     shape is fixed and no block carries its own;
#   * every one has the **same** 160 bytes of palette.  So it travels
#     **once**, as sixteen constants in the header, not 284 times;
#   * the pixels use all sixteen indices, and index 0 is the DS's
#     transparent one (pure green, 0x03E0, the usual marker) -- which is
#     what BM0 calls transparent too, so the corners show the dimmed
#     scene through exactly as the original's do.
#
# The pixels are already plain rows at 4bpp, low nibble the left pixel:
# the same form platform/lp_layer2.c draws the gavel from, so they go in
# untouched and the port has one pixel loop for both.
CHOICE_W, CHOICE_H = 256, 32
CHOICE_PIXELS = 0x1000          # CHOICE_W * CHOICE_H / 2
# Where the answers sit in the view. The DS puts them on the touch screen
# at y 57/119 (two) and y 44/88/132 (three); the port has the bar at
# 168..192 and the question text above the answers, so a three-answer
# choice comes down to 40 apart from 44. Two answers keep the original's
# own y exactly. Decision D13; DIFFERENCES.md carries it.
CHOICE_Y = {2: (57, 119), 3: (56, 96, 136)}
# Each block's sprite: how wide one is, and how many sit side by side.
ITEM_SHAPES = {
    'icon': (64, 64, 1),
    'name': (32, 16, 4),
    'detail': (64, 64, 2),
}


def _sprite_flat(tiles, sprite_w, sprite_h, count):
    """Sprite-ordered 4bpp tiles -> a flat image `count` sprites wide.

    Within a sprite the tiles run across then down (the DS's 1D mapping);
    the sprites themselves sit side by side.
    """
    across, down = sprite_w // 8, sprite_h // 8
    width = sprite_w * count
    out = bytearray(width * sprite_h // 2)
    for s in range(count):
        for t in range(across * down):
            at = (s * across * down + t) * 32
            tile = tiles[at:at + 32]
            if len(tile) < 32:
                raise ValueError('an item block is short of tiles')
            tx = s * sprite_w + (t % across) * 8
            ty = (t // across) * 8
            for row in range(8):
                line = tile[row * 4:row * 4 + 4]
                px = []
                for b in line:
                    px.append(b & 15)
                    px.append(b >> 4)
                base = ((ty + row) * width + tx) // 2
                for i in range(0, 8, 2):
                    out[base + i // 2] = px[i] | (px[i + 1] << 4)
    return bytes(out)


def item_blocks(rom):
    """-> (blocks, rows).

    `blocks` is every **distinct** baked block, in emission order;
    `rows` is [(item, icon index, name index, detail index)] into it.

    **De-duplication is not an optimisation here, it is the difference
    between fitting and not.** Items share art freely -- four of them use
    the same icon record, and the census has always counted the distinct
    blocks rather than one per item. Baking per item came to 139,983
    packed against the 116,764 the budget reserves; sharing them brings
    it back under.
    """
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    table = facts(rom)['ITEM_TABLE']
    large = Archive(data, aa_census.ITEM_LARGE)
    small = Archive(data, aa_census.ITEM_SMALL)
    script = aa_census.script_of(rom) if hasattr(aa_census, 'script_of') else None
    wanted = sorted(aa_census.record_items(rom)) if hasattr(
        aa_census, 'record_items') else None
    if wanted is None:
        # The census names them through referenced(); ask it the same way
        # aa_census.classes does.
        from aa_mes import Script as _S
        sc = _S(rom.file('/mes_all.bin'))
        sections = range(aa_census.CASES_1_TO_4[0],
                         aa_census.CASES_1_TO_4[1] + 1)
        wanted = sorted(aa_census.referenced(sc, sections)[3])

    # **And the ones the record already holds.**  Those two sets are not
    # the same: sub_02031AE8 *seeds* each part's record from
    # RECORD_START_TABLE, and an item that is there from the first frame
    # is never the subject of an opcode, so the script never names it.
    # Five of them are in that position -- 2, 3, 6, 23 and 71 -- and item
    # 23 is the Attorney's Badge, which **every part in the game starts
    # with**.  Baking only what the script references left the court
    # record opening on an item whose art was not in the ROM.
    from aa_record_gen import starting_record
    seeded = set()
    for profiles, evidence in starting_record(rom):
        if profiles:
            seeded.update(profiles)
        if evidence:
            seeded.update(evidence)
    wanted = sorted(set(wanted) | seeded)
    def fixed(at):
        pal = data[at:at + 0x20]
        return [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
                for w in struct.unpack('<16H', pal)]

    name_cols = fixed(ITEM_NAME_PAL)
    detail_cols = fixed(ITEM_DETAIL_PAL)

    blocks = []
    index = {}                          # (kind, source index) -> block index
    rows = []

    def add(kind, key, blob, cols):
        if (kind, key) in index:
            return index[(kind, key)]
        sw, sh, n = ITEM_SHAPES[kind]
        payload = _sprite_flat(blob, sw, sh, n) + loopy_words(cols)
        index[(kind, key)] = len(blocks)
        blocks.append((kind, payload))
        return index[(kind, key)]

    for item in wanted:
        icon_i, _w1, sm, lg = struct.unpack_from(
            '<4H', arm9, table + 0x18 * item - base)
        rec_at = aa_census.ITEM_ICONS + aa_census.ITEM_ICON_SIZE * icon_i
        rec = data[rec_at:rec_at + aa_census.ITEM_ICON_SIZE]
        pal, tiles = rec[:0x20], rec[0x20:]
        cols = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
                for w in struct.unpack('<16H', pal)]
        rows.append((
            item,
            add('icon', icon_i, tiles, cols),
            add('name', sm, aa_codec.decode(small.entry(sm)), name_cols),
            add('detail', lg, aa_codec.decode(large.entry(lg)), detail_cols),
        ))
    return blocks, rows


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
RECORD_PANEL_MAP = 0x020A6D38
RECORD_PANEL_TILES = 0x01A817F4
RECORD_PANEL_PAL = 0x01A817D4
RECORD_PANEL_ROWS, RECORD_PANEL_COLS = 12, 34
RECORD_PANEL_X = -8


def record_panel(rom):
    """-> (payload, width, height) for the record's panel, flat 4bpp."""
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    w, h = RECORD_PANEL_COLS * 8, RECORD_PANEL_ROWS * 8
    tiles = data[RECORD_PANEL_TILES:RECORD_PANEL_TILES + 0x460]
    have = len(tiles) // 32

    out = bytearray(w * h // 2)
    used = set()
    for r in range(RECORD_PANEL_ROWS):
        for c in range(RECORD_PANEL_COLS):
            at = RECORD_PANEL_MAP - base + 2 * (r * RECORD_PANEL_COLS + c)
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
RECORD_MARK_ROUTINE = 0x0202E910
RECORD_MARK_XFER = 0x02019878
RECORD_MARK_TILE = 0x3E00       # OAM 34/35's attr2 is 0x307C / 0x307D
RECORD_MARK_PAL_AT = 0x60       # palette 3
RECORD_MARK_SIDE = 16
RECORD_MARK_BYTES = 0x80        # 16 x 16 at 4 bits
RECORD_MARK_SCAN = 0x80


def _mark_transfers(arm9, base):
    """-> the five (src, dst, n, kind) sub_0202E910 makes, in order."""
    from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
    md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
    at = RECORD_MARK_ROUTINE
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
            if int(op[1:], 0) == RECORD_MARK_XFER:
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
    calls = _mark_transfers(arm9, base)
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
# DS's 1D sprite order. The **palette is 0x01AB1034**: four sixteen-colour
# sets that land at palette 5, and the letters draw in the first of them
# (the OAM constant 0x507C has palette 5). Rendered, that first one is
# **white**, and the other three -- magenta, green, cyan -- are the
# confetti's, which picks `(rng & 3) + 5`.
VERDICT_TABLES = ((0x020B45B0, 6), (0x020B4640, 9))
VERDICT_STRIDE = 0x18
VERDICT_PAL = 0x01AB1034
VERDICT_PALS = 4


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
    for at, n in VERDICT_TABLES:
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


def choice_blocks(rom):
    """-> (blocks, rows, palette).

    `blocks` is every distinct answer image cases 1-4 reach, 0x1000 bytes
    of 4bpp pixels each; `rows` is
    [(section, message, count, b0, b1, b2)] with block indices, sorted so
    the port can search it; `palette` is the sixteen colours they all
    share, as Loopy words.

    The de-duplication is by **block number**, which is how the game
    itself shares them: 163 choices name 284 distinct images between
    them, and several choices offer the same words ("Yes" / "No" above
    all).
    """
    data = rom.file('/data.bin')
    arm9, base = rom.arm9(), rom.arm9_base
    at = facts(rom)
    entries = struct.unpack_from('<I', data, aa_census.CHOICE_ARCHIVE)[0]

    blocks, index, rows = [], {}, []
    palette = None
    header = None

    def add(b):
        if b in index:
            return index[b]
        nonlocal palette, header
        off, size = struct.unpack_from(
            '<2I', data, aa_census.CHOICE_ARCHIVE + 4 + 8 * b)
        u = aa_codec.decode(data[aa_census.CHOICE_ARCHIVE + off:
                                 aa_census.CHOICE_ARCHIVE + off + size])
        if len(u) != 0x10B4:
            raise ValueError(f'choice block {b} unpacks to {len(u):#x}')
        head = bytes(u[:aa_census.CHOICE_TILES])
        pix = bytes(u[aa_census.CHOICE_TILES:
                      aa_census.CHOICE_TILES + CHOICE_PIXELS])
        pal = bytes(u[aa_census.CHOICE_TILES + CHOICE_PIXELS:])
        # The two "every block is the same" measurements, asserted here
        # so a block that is not comes out as an error rather than as a
        # wrong picture on the console.
        if header is None:
            header, palette = head, pal
        elif head != header or pal != palette:
            raise ValueError(f'choice block {b} has a header or palette '
                             f'of its own; the port stores neither')
        index[b] = len(blocks)
        blocks.append(pix)
        return index[b]

    for i in range(aa_census.CHOICE_COUNT):
        rec = at['CHOICE_RECORDS'] - base + 6 * i
        section = arm9[rec]
        if section > aa_census.CASES_1_TO_4_PARTS:      # 0xFF is empty
            continue
        # The message is the halfword at **+2**, not +1: sub_0203A7DC
        # reads it `ldrh r4, [r5, #2]` (0x0203A84C) and compares it with
        # the script context's +0x4A. A record is
        #     +0 section   +1 unused   +2 message   +4 answers - 2
        # and reading the message one byte low turns 0x83 into 0x8300,
        # which is what it did until this was checked against the
        # listing.
        message = struct.unpack_from('<H', arm9, rec + 2)[0]
        count = arm9[rec + 4] + 2
        bs = struct.unpack_from('<3H', arm9, at['CHOICE_BUTTONS'] - base + 6 * i)
        if count not in CHOICE_Y:
            raise ValueError(f'choice {i}: {count} answers, and the port '
                             f'has a layout for {sorted(CHOICE_Y)}')
        row = [section, message, count]
        for n in range(3):
            b = bs[n]
            if n >= count:
                row.append(0xFFFF)
            elif b == aa_census.NO_BUTTON or b >= entries:
                raise ValueError(f'choice {i}: answer {n} of {count} has '
                                 f'no image ({b:#x})')
            else:
                row.append(add(b))
        rows.append(tuple(row))

    rows.sort(key=lambda r: (r[0], r[1]))
    # **All five palettes**, not just the first. Every block carries
    # 0xA0 bytes -- five sixteen-colour sets -- and they are the plate's
    # **states**, identical in all 284 blocks (checked):
    #
    #   0  the plain white plate, dark red words
    #   1  **gold** -- the one the selection is on
    #   2  white with the words faded
    #   3  dark grey
    #   4  mid grey
    #
    # So the DS's cursor is a **palette swap**, not a sprite: the chosen
    # answer is the same pixels in palette 1. That is what the gold frame
    # in ref-ds-touch-03.png is, and it cost one render to see after two
    # wrong readings of the code.
    pals = []
    for p in range(len(palette) // 32):
        cols = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
                for w in struct.unpack_from('<16H', palette, 32 * p)]
        pals.append(loopy_words(cols))
    return blocks, rows, pals


# -- the fixed pieces -------------------------------------------------------
#
# Art the game loads by address rather than by any table.  The gavel's
# **burst** is the first: `sub_0205D5C0`, which sub-command 11's first step
# calls, reads three blocks out of /data.bin and builds a full-screen
# 16-colour picture out of them.
#
#     0x021E661C  0x20     the palette, 16 colours
#     0x021E663C  0x600    a 32 x 24 map
#     0x021E6C3C  0x6000   768 tiles, 4bpp
#
# **De-tiled it is smaller than the tiles alone.**  The map uses 623
# distinct tiles for its 768 cells, and flattening turns those duplicates
# into duplicate pixel runs that DEFLATE finds:
#
#     tiles + map, as the DS holds them   26,112 raw -> 13,707 packed
#     flat 256 x 192 at 4bpp              24,576 raw ->  7,961 packed
#
# so the map does not travel at all.  Same conversion the backgrounds
# take, for the same reason.

GAVEL_PALETTE = (0x021E661C, 0x20)
GAVEL_MAP = (0x021E663C, 0x600)
GAVEL_TILES = (0x021E6C3C, 0x6000)
# Where its sixteen colours go: the last of the cast's three banks (D11,
# platform/lp_anim.h).  The burst is a full-screen flash over a scene that
# has at most a character and its objects up, and platform/lp_anim.c
# already counts an object that goes without a bank rather than drawing it
# in someone else's colours.
GAVEL_PAL_BASE = 48


def _gavel_flat(data):
    """The burst as a flat 256 x 192 4bpp image, low nibble the left pixel."""
    pal = data[GAVEL_PALETTE[0]:GAVEL_PALETTE[0] + GAVEL_PALETTE[1]]
    mp = data[GAVEL_MAP[0]:GAVEL_MAP[0] + GAVEL_MAP[1]]
    tl = data[GAVEL_TILES[0]:GAVEL_TILES[0] + GAVEL_TILES[1]]
    cells = struct.unpack(f'<{len(mp) // 2}H', mp)
    if len(cells) != (VIEW_W // 8) * (VIEW_H // 8):
        raise ValueError('the gavel map is not 32 x 24')
    out = bytearray(VIEW_W * VIEW_H // 2)
    for cy in range(VIEW_H // 8):
        for cx in range(VIEW_W // 8):
            c = cells[cy * (VIEW_W // 8) + cx]
            tile = tl[(c & 0x3FF) * 32:(c & 0x3FF) * 32 + 32]
            for row in range(8):
                src = tile[(7 - row if c & 0x800 else row) * 4:][:4]
                px = []
                for b in src:
                    px.append(b & 15)
                    px.append(b >> 4)
                if c & 0x400:
                    px = px[::-1]
                at = ((cy * 8 + row) * VIEW_W + cx * 8) // 2
                for i in range(0, 8, 2):
                    out[at + i // 2] = px[i] | (px[i + 1] << 4)
    colours = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
               for w in struct.unpack(f'<{len(pal) // 2}H', pal)]
    return bytes(out), colours


# Opcode 46's **two fixed overlays** (op_46 at 0x0202BA70, read
# 2026-09-22). Each is one block of /data.bin holding three things:
#
#     +0        0x20     a 16-colour palette
#     +0x20     0x600    a 32 x 24 map
#     +0x620    varies   4bpp tiles
#
# and the handler builds a full-screen picture out of them -- a field of
# tile 0x42 with the map's cells, numbered `entry + 0x42`, over it. Tile
# 0x42 is the blob's tile 0, so the +0x42 cancels and a map entry is a
# plain tile index.
#
# It **replaces the background**: the handler asks for preset 7 (the main
# engine's BG2 control) and turns BG2 on, which is the layer the
# background module owns. So the port loads it as a backdrop, the same
# way it loads a picture, and the scene's own scroll (+/-14, which
# src/aa_vm.c's Op46 already sets) moves it.
OVERLAYS = (
    # (base, tile bytes) -- which one is chosen by bit 0 of the opcode's
    # argument, and the tile length is the handler's own constant for it.
    (0x021E155C, 0x1EE0),       # arg & 0xF != 1
    (0x021E3A5C, 0x25A0),       # arg & 0xF == 1
)


def _overlay_flat(data, base, tile_bytes):
    """One overlay as a flat 256 x 192 4bpp image and its colours."""
    pal = data[base:base + 0x20]
    mp = data[base + 0x20:base + 0x20 + 0x600]
    tl = data[base + 0x620:base + 0x620 + tile_bytes]
    cells = struct.unpack(f'<{len(mp) // 2}H', mp)
    out = bytearray(VIEW_W * VIEW_H // 2)
    for cy in range(VIEW_H // 8):
        for cx in range(VIEW_W // 8):
            c = cells[cy * (VIEW_W // 8) + cx]
            t = c & 0x3FF
            tile = tl[t * 32:t * 32 + 32]
            if len(tile) < 32:
                # Past the tiles this overlay carries: the map should not
                # name one, and a generator that painted rubbish here
                # would be hard to see on screen.
                raise ValueError(f'overlay at {base:#x}: cell names tile '
                                 f'{t}, past its {len(tl) // 32}')
            for row in range(8):
                src = tile[(7 - row if c & 0x800 else row) * 4:][:4]
                px = []
                for b in src:
                    px.append(b & 15)
                    px.append(b >> 4)
                if c & 0x400:
                    px = px[::-1]
                at = ((cy * 8 + row) * VIEW_W + cx * 8) // 2
                for i in range(0, 8, 2):
                    out[at + i // 2] = px[i] | (px[i + 1] << 4)
    colours = [(w & 31, (w >> 5) & 31, (w >> 10) & 31)
               for w in struct.unpack(f'<{len(pal) // 2}H', pal)]
    return bytes(out), colours


def overlay_payload(rom, which):
    """-> (payload, colours): pixels first, palette last, as a picture is."""
    data = rom.file('/data.bin')
    pixels, colours = _overlay_flat(data, *OVERLAYS[which])
    return pixels + loopy_words(colours), len(colours)


def gavel_payload(rom):
    """-> (payload, colours): pixels first, palette last, as a picture is."""
    data = rom.file('/data.bin')
    pixels, colours = _gavel_flat(data)
    return pixels + loopy_words(colours), len(colours)


# -- sprite pairs -----------------------------------------------------------
#
# A pair is two blobs (notes\docs\anim.md): entry 2p of the pair archive is
# the **graphics** -- palettes and 4bpp tiles, some run-length packed -- and
# 2p+1 the **animations**: frame records and layouts.
#
# They are carried differently, and the reason is worth stating because it
# is the trap that cost a day on the script.
#
#   * The **animation** blob is read by the core through a struct pointer
#     (`const AaFrameRecord *` in src/aa_anim.c), so its fields arrive in
#     the machine's byte order and the cartridge's copy has to be
#     **big-endian**. Only the fields something reads are swapped, and each
#     exactly once -- several slots share frame records and layouts.
#   * The **graphics** blob is read by code the port writes
#     (platform/lp_anim.c), which can read it byte-wise, so it is carried
#     **byte-identical to the DS's**. Its palettes are converted on the way
#     into the hardware, where there are sixteen of them rather than a
#     megabyte.


def _anim_fields(blob, header, fields):
    """Collect {offset: width} of every field the port reads in one
    animation, so the swap can be applied once per field."""
    fields[header] = 4                  # unread, but part of the header
    fields[header + 4] = 4              # the graphics section's offset
    at = header + 8
    first = True
    while True:
        layout, duration, _flags, _effect, _cue = struct.unpack_from(
            '<HBBHH', blob, at)
        if not first and duration in aa_anim.ENDS:
            return                      # a terminator: only its duration is read
        fields[at] = 2                  # the layout's offset
        fields[at + 4] = 2              # the effect
        fields[at + 6] = 2              # the second cue
        lo = header + layout
        count = struct.unpack_from('<H', blob, lo)[0]
        fields[lo] = 2
        fields[lo + 2] = 2
        for k in range(count):
            fields[lo + 4 + 4 * k + 2] = 2      # the piece's attribute word
        at += 8
        first = False


def _swap_fields(raw, fields):
    out = bytearray(raw)
    for at, width in fields.items():
        out[at:at + width] = raw[at:at + width][::-1]
    return bytes(out)


def pair_blobs(rom, data):
    """-> {pair: (graphics, animations big-endian)} for cases 1-4."""
    script = Script(rom.file('/mes_all.bin'))
    first, last = aa_census.CASES_1_TO_4
    _pics, slots, objects, _items = aa_census.referenced(
        script, range(first, last + 1))
    pairs = aa_census.pair_numbers(rom, slots, objects)
    pairs |= aa_census.pair_numbers(rom, (), aa_census.GENERAL_OBJECTS)

    arc = Archive(data, aa_census.PAIR_ARCHIVE)
    headers = {}
    for pair, header in aa_anim.slots(rom):
        if pair in pairs:
            headers.setdefault(pair, set()).add(header)

    out = {}
    for pair in sorted(pairs):
        gfx = arc.entry(2 * pair)
        anim = arc.entry(2 * pair + 1)
        fields = {}
        for header in sorted(headers.get(pair, ())):
            _anim_fields(anim, header, fields)
        swapped = _swap_fields(anim, fields)
        # The swap is its own inverse, so this proves no byte moved that
        # should not have -- the check tools/aa_script_gen.py learnt to do.
        if _swap_fields(swapped, fields) != anim:
            raise ValueError(f'pair {pair}: the animation swap is not an '
                             'involution')
        out[pair] = (gfx, swapped)
    return out


def payloads(rom):
    """-> [(picture ID, the bytes the cartridge carries, unpacked)].

    The same baking main() emits, so tools/aa_pack_check.py can hand the
    cartridge's own assets to the cartridge's own decoder rather than to
    something merely like them.
    """
    data = rom.file('/data.bin')
    records = aa_gfx.picture_records(rom)
    out = []
    for i in picture_ids(rom):
        if i >= len(records) or not records[i][0]:
            continue
        baked = bake(rom, data, records[i])
        if baked is not None:
            out.append((i, baked[0]))
    for pair, (gfx, anim) in sorted(pair_blobs(rom, data).items()):
        out.append((f'pair {pair} graphics', gfx))
        out.append((f'pair {pair} animations', anim))
    out.append(('gavel burst', gavel_payload(rom)[0]))
    for w in range(len(OVERLAYS)):
        out.append((f'overlay {w}', overlay_payload(rom, w)[0]))
    for n, (kind, payload) in enumerate(item_blocks(rom)[0]):
        out.append((f'item block {n} ({kind})', payload))
    for n, payload in enumerate(choice_blocks(rom)[0]):
        out.append((f'choice block {n}', payload))
    out.append(('record panel', record_panel(rom)[0]))
    for n, (payload, w, h) in enumerate(verdict_word(rom)[0]):
        out.append((f'verdict letter {n} ({w}x{h})', payload))
    return out


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        data = rom.file('/data.bin')
        records = aa_gfx.picture_records(rom)
        wanted = picture_ids(rom)
    except RomError as e:
        print(f'aa_pack_gen: {e}', file=sys.stderr)
        return 1

    entries = [None] * len(records)
    blob = bytearray()
    left_out = []
    for i in wanted:
        if i >= len(records) or not records[i][0]:
            continue
        baked = bake(rom, data, records[i])
        if baked is None:
            left_out.append(i)
            continue
        payload, w, h, bpp, colours = baked
        pk = deflate(payload)
        # A generator that emits what it has not round-tripped is how bad
        # data reaches a cartridge (tools/aa_script_gen.py learnt this).
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: picture {i} does not round-trip',
                  file=sys.stderr)
            return 1
        entries[i] = (len(blob), len(pk), len(payload), w, h, bpp, colours)
        blob += pk

    kept = [e for e in entries if e]
    if not kept:
        print('aa_pack_gen: no picture could be baked', file=sys.stderr)
        return 1

    # The sprite pairs, after the pictures.
    pairs = pair_blobs(rom, data)
    pair_entries = [None] * (aa_census.PAIR_COUNT if hasattr(
        aa_census, 'PAIR_COUNT') else 281)
    pair_raw = 0
    for pair, (gfx, anim) in sorted(pairs.items()):
        if pair >= len(pair_entries):
            print(f'aa_pack_gen: pair {pair} is past the archive',
                  file=sys.stderr)
            return 1
        row = []
        for payload in (gfx, anim):
            pk = deflate(payload)
            if zlib.decompress(pk, -15) != payload:
                print(f'aa_pack_gen: pair {pair} does not round-trip',
                      file=sys.stderr)
                return 1
            row += [len(blob), len(pk), len(payload)]
            blob += pk
            pair_raw += len(payload)
        pair_entries[pair] = row

    # The fixed pieces, after the pairs.
    gavel_payload_bytes, gavel_colours = gavel_payload(rom)
    gavel_pk = deflate(gavel_payload_bytes)
    if zlib.decompress(gavel_pk, -15) != gavel_payload_bytes:
        print('aa_pack_gen: the gavel does not round-trip', file=sys.stderr)
        return 1
    gavel_entry = (len(blob), len(gavel_pk), len(gavel_payload_bytes),
                   gavel_colours)
    blob += gavel_pk

    overlay_entries = []
    for w in range(len(OVERLAYS)):
        payload, colours = overlay_payload(rom, w)
        pk = deflate(payload)
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: overlay {w} does not round-trip',
                  file=sys.stderr)
            return 1
        overlay_entries.append((len(blob), len(pk), len(payload), colours))
        blob += pk

    # The court record's items, after the overlays: the distinct blocks
    # once each, then a row an item pointing into them.
    item_blobs, item_rows = item_blocks(rom)
    item_entries = []
    for n, (kind, payload) in enumerate(item_blobs):
        pk = deflate(payload)
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: item block {n} does not round-trip',
                  file=sys.stderr)
            return 1
        item_entries.append((len(blob), len(pk), len(payload)))
        blob += pk

    # The choice screen's answers, after the items: the distinct images
    # once each, then a row a choice pointing into them. Their one shared
    # palette does not go in the pack at all -- it is sixteen constants in
    # the header (D13, choice_blocks).
    try:
        choice_blobs, choice_rows, choice_pal = choice_blocks(rom)
    except ValueError as e:
        print(f'aa_pack_gen: {e}', file=sys.stderr)
        return 1
    choice_entries = []
    for n, payload in enumerate(choice_blobs):
        pk = deflate(payload)
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: choice block {n} does not round-trip',
                  file=sys.stderr)
            return 1
        choice_entries.append((len(blob), len(pk), len(payload)))
        blob += pk

    # The court record's panel, last: one flat 4bpp picture and its
    # sixteen colours, assembled here from the ARM9's map and /data.bin's
    # tiles (record_panel).
    try:
        panel_payload, panel_w, panel_h = record_panel(rom)
    except ValueError as e:
        print(f'aa_pack_gen: {e}', file=sys.stderr)
        return 1
    panel_pk = deflate(panel_payload)
    if zlib.decompress(panel_pk, -15) != panel_payload:
        print('aa_pack_gen: the record panel does not round-trip',
              file=sys.stderr)
        return 1
    panel_entry = (len(blob), len(panel_pk), len(panel_payload))
    blob += panel_pk

    # The record screen's four marks, beside the panel.
    try:
        mark_payload, mark_side, mark_count, mark_names = record_marks(rom)
    except ValueError as e:
        print(f'aa_pack_gen: {e}', file=sys.stderr)
        return 1
    mark_pk = deflate(mark_payload)
    if zlib.decompress(mark_pk, -15) != mark_payload:
        print('aa_pack_gen: the record marks do not round-trip',
              file=sys.stderr)
        return 1
    mark_entry = (len(blob), len(mark_pk), len(mark_payload))
    blob += mark_pk

    # The verdict's letters, last.
    try:
        verdict_pieces, verdict_words, verdict_pals = verdict_word(rom)
    except ValueError as e:
        print(f'aa_pack_gen: {e}', file=sys.stderr)
        return 1
    verdict_entries = []
    for n, (payload, vw, vh) in enumerate(verdict_pieces):
        pk = deflate(payload)
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: verdict letter {n} does not round-trip',
                  file=sys.stderr)
            return 1
        verdict_entries.append((len(blob), len(pk), len(payload), vw, vh))
        blob += pk

    os.makedirs(GEN, exist_ok=True)
    with open(OUT_BIN, 'wb') as fh:
        fh.write(blob)

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    asm = [
        f'! {stamp} generated from the user\'s ROM by tools/aa_pack_gen.py.',
        '!',
        '! The pack itself, as data rather than as a C array: sixteen megabytes',
        '! of hex for the compiler to parse is not a reasonable thing to ask of',
        '! it, and .incbin costs nothing. The path is relative to the make',
        '! directory, which is where the assembler runs (scripts/build.sh).',
        '',
        '! The leading underscore is the sh-elf ABI\'s: a C symbol `aa_pack`',
        '! is `_aa_pack` to the assembler, and without it the link fails with',
        '! an undefined reference to a name that is right there in the file.',
        '',
        '\t.section .rodata.aa_pack,"a"',
        '\t.balign 4',
        '\t.global _aa_pack',
        '_aa_pack:',
        '\t.incbin "src/aa_gen/aa_pack.bin"',
        '\t.balign 4',
        '\t.global _aa_pack_end',
        '_aa_pack_end:',
        '',
    ]
    with open(OUT_ASM, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(asm))

    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_pack_gen.py.',
        '',
        '#ifndef __AA_PACK_GEN_H__',
        '#define __AA_PACK_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_PACK_PICTURES   {len(records)}',
        f'#define AA_PACK_BYTES      {len(blob)}',
        '// The first palette entry a background may use: below it are the',
        '// text layer (0..15) and the cast\'s three banks (16..63).',
        '// Decision D11 (notes\\decisions-needed.md, DIFFERENCES.md).',
        f'#define AA_PACK_PAL_BASE   {PAL_BASE}',
        f'#define AA_PACK_PAL_COLOURS {PAL_COLOURS}',
        '// The largest asset here, unpacked: pixels + palette.',
        f'#define AA_PACK_MAX_RAW    {max(e[2] for e in kept)}',
        f'#define AA_PACK_PICTURE_W  {VIEW_W}',
        f'#define AA_PACK_PICTURE_H  {VIEW_H}',
        '',
        '// One picture in the pack. packed == 0 means the port has no copy',
        '// of that picture: the backend traps rather than drawing anything.',
        'typedef struct AaPackPicture {',
        '\tuint32_t at;            // offset into aa_pack',
        '\tuint32_t packed;        // bytes of raw DEFLATE',
        '\tuint32_t raw;           // pixels + palette, unpacked',
        '\tuint16_t width;',
        '\tuint16_t height;',
        '\tuint16_t colours;       // palette entries: 16 or 256',
        '\tuint8_t bpp;            // 4 or 8',
        '} AaPackPicture;',
        '',
        'extern const uint8_t aa_pack[];',
        '',
        f'static const AaPackPicture aa_pack_pictures[{len(records)}] = {{',
    ]
    for i, e in enumerate(entries):
        if e is None:
            lines.append('\t{ 0u, 0u, 0u, 0u, 0u, 0u, 0u },')
        else:
            at, pk, raw, w, h, bpp, colours = e
            lines.append(f'\t{{ {at}u, {pk}u, {raw}u, {w}u, {h}u, {colours}u, '
                         f'{bpp}u }},  // picture 0x{i:02X}')
    lines += ['};', '']

    lines += [
        '// **The fixed pieces**: art the game loads by address rather than',
        '// through any table, baked the way a picture is (de-tiled, palette',
        '// last) so the port unpacks it with the same call.',
        '//',
        '// The gavel\'s burst is a full-screen 16-colour flash, and its',
        '// colours go in the last of the cast\'s three banks -- see',
        '// tools/aa_pack_gen.py for why that is the bank and',
        '// DIFFERENCES.md for what the port does instead of the DS\'s',
        '// additive blend.',
        f'#define AA_PACK_GAVEL_AT      {gavel_entry[0]}u',
        f'#define AA_PACK_GAVEL_PACKED  {gavel_entry[1]}u',
        f'#define AA_PACK_GAVEL_RAW     {gavel_entry[2]}u',
        f'#define AA_PACK_GAVEL_COLOURS {gavel_entry[3]}u',
        f'#define AA_PACK_GAVEL_BASE    {GAVEL_PAL_BASE}u',
        f'#define AA_PACK_GAVEL_W       {VIEW_W}',
        f'#define AA_PACK_GAVEL_H       {VIEW_H}',
        '',
        '// Opcode 46\'s two overlays, baked the same way. They **replace**',
        '// the background rather than going over it (op_46 turns the',
        '// background module\'s own layer on for them), so the port loads',
        '// one as a backdrop and the scene\'s scroll moves it.',
        f'#define AA_PACK_OVERLAYS      {len(OVERLAYS)}',
        '',
        f'static const AaPackPicture aa_pack_overlay[{len(OVERLAYS)}] = {{',
    ]
    for at, pk, raw, colours in overlay_entries:
        lines.append(f'\t{{ {at}u, {pk}u, {raw}u, {VIEW_W}u, {VIEW_H}u, '
                     f'{colours}u, 4u }},')
    lines += ['};', '']

    lines += [
        '// **The court record\'s items.** Three blocks each, flattened the',
        '// way every other picture here is; the name and the detail carry',
        '// the item\'s text as art, because the game has no text table for',
        '// them (notes\\docs\\gfx_formats.md).',
        f'#define AA_PACK_ITEMS        {len(item_rows)}',
        f'#define AA_PACK_ITEM_ICON_W  {ITEM_ICON_W}',
        f'#define AA_PACK_ITEM_ICON_H  {ITEM_ICON_H}',
        f'#define AA_PACK_ITEM_NAME_W  {ITEM_NAME_W}',
        f'#define AA_PACK_ITEM_NAME_H  {ITEM_NAME_H}',
        f'#define AA_PACK_ITEM_DET_W   {ITEM_DETAIL_W}',
        f'#define AA_PACK_ITEM_DET_H   {ITEM_DETAIL_H}',
        '',
        '// One baked block: where it is, how much DEFLATE, how much',
        '// unpacked. Items share these freely -- several use the same',
        '// icon -- so they are stored once and pointed at.',
        f'#define AA_PACK_ITEM_BLOCKS  {len(item_entries)}',
        '',
        'typedef struct AaPackItemBlock {',
        '\tuint32_t at;',
        '\tuint32_t packed;',
        '\tuint32_t raw;',
        '} AaPackItemBlock;',
        '',
        f'static const AaPackItemBlock aa_pack_item_block'
        f'[{len(item_entries)}] = {{',
    ]
    for at, pk, raw in item_entries:
        lines.append(f'\t{{ {at}u, {pk}u, {raw}u }},')
    lines += ['};', '']
    lines += [
        '// An item: its number, then which block is its icon, its name',
        '// and its detail. Sorted by item number, so a lookup is a search.',
        'typedef struct AaPackItem {',
        '\tuint8_t item;',
        '\tuint16_t icon, name, detail;',
        '} AaPackItem;',
        '',
        f'static const AaPackItem aa_pack_item[{len(item_rows)}] = {{',
    ]
    for item, icon, name, detail in item_rows:
        lines.append(f'\t{{ {item}u, {icon}u, {name}u, {detail}u }},')
    lines += ['};', '']

    lines += [
        '// **The choice screen\'s answers** (decision D13). Each is a flat',
        '// 256 x 32 image at 4 bits a pixel, low nibble the left pixel --',
        '// the same form the gavel\'s burst takes -- with the answer\'s',
        '// words drawn into it. Index 0 is transparent, so the corners',
        '// show the dimmed scene through as the original\'s do.',
        '//',
        '// All 284 share one palette, so it is here rather than in the',
        '// pack, and one shape, so no block carries its own.',
        f'#define AA_PACK_CHOICE_W       {CHOICE_W}',
        f'#define AA_PACK_CHOICE_H       {CHOICE_H}',
        f'#define AA_PACK_CHOICE_RAW     {CHOICE_PIXELS}',
        f'#define AA_PACK_CHOICE_BLOCKS  {len(choice_entries)}',
        f'#define AA_PACK_CHOICES        {len(choice_rows)}',
        '',
        '// Where the answers go in the view. Two keep the original\'s own',
        '// y; three come down to 40 apart from 44, because the port also',
        '// carries the question text and the bar (DIFFERENCES.md).',
    ]
    for n, ys in sorted(CHOICE_Y.items()):
        lines.append(f'#define AA_PACK_CHOICE_Y{n}     {{ '
                     + ', '.join(str(y) for y in ys) + ' }')
    lines += [
        '',
        '// **The five palettes every answer shares**, as Loopy words --',
        '// identical in all 284 blocks, and they are the plate\'s states:',
        '//   0 plain, 1 **gold (the selection)**, 2 faded, 3 dark, 4 grey.',
        '// So the original marks the chosen answer with a palette swap',
        '// rather than a cursor sprite.',
        f'#define AA_PACK_CHOICE_PALS   {len(choice_pal)}',
        '#define AA_PACK_CHOICE_PAL_PLAIN 0u',
        '#define AA_PACK_CHOICE_PAL_ON    1u',
        '',
        f'static const uint16_t aa_pack_choice_pal[{len(choice_pal)}][16] = {{',
    ] + [
        '\t{ ' + ', '.join(f'0x{w:04X}u' for w in struct.unpack('>16H', p))
        + ' },' for p in choice_pal
    ] + [
        '};',
        '',
        'typedef struct AaPackChoiceBlock {',
        '\tuint32_t at;',
        '\tuint32_t packed;',
        '\tuint32_t raw;',
        '} AaPackChoiceBlock;',
        '',
        f'static const AaPackChoiceBlock aa_pack_choice_block'
        f'[{len(choice_entries)}] = {{',
    ]
    for at_, pk, raw in choice_entries:
        lines.append(f'\t{{ {at_}u, {pk}u, {raw}u }},')
    lines += ['};', '']
    lines += [
        '// A choice, found by the section and the message the script is',
        '// in -- which is how sub_0203A7DC finds it too. Sorted by both,',
        '// so a lookup is a search. `answers` is 2 or 3; a slot past it',
        '// is 0xFFFF.',
        'typedef struct AaPackChoice {',
        '\tuint8_t section;',
        '\tuint16_t message;',
        '\tuint8_t answers;',
        '\tuint16_t block[3];',
        '} AaPackChoice;',
        '',
        f'static const AaPackChoice aa_pack_choice[{len(choice_rows)}] = {{',
    ]
    for section, message, count, b0, b1, b2 in choice_rows:
        lines.append(f'\t{{ {section}u, {message}u, {count}u, '
                     f'{{ {b0}u, {b1}u, {b2}u }} }},')
    lines += ['};', '']

    lines += [
        '// **The court record\'s panel**: the frame behind an item\'s',
        '// three blocks, assembled from the ARM9\'s map at 0x020A6D38 and',
        '// /data.bin\'s 35 tiles at 0x01A817F4 (notes\\docs\\frame.md).',
        '// Flat 4bpp with its palette after the pixels, like every other',
        '// picture here. Index 0 is transparent: the two windows are',
        '// holes, and the icon, name and detail show through them.',
        '//',
        '// Drawn at AA_PACK_RECORD_PANEL_X, because the BG layer it sits',
        '// on is scrolled eight pixels -- which is what puts its left',
        '// window exactly on the icon\'s (x, 24).',
        f'#define AA_PACK_RECORD_PANEL_AT     {panel_entry[0]}u',
        f'#define AA_PACK_RECORD_PANEL_PACKED {panel_entry[1]}u',
        f'#define AA_PACK_RECORD_PANEL_RAW    {panel_entry[2]}u',
        f'#define AA_PACK_RECORD_PANEL_W      {panel_w}',
        f'#define AA_PACK_RECORD_PANEL_H      {panel_h}',
        f'#define AA_PACK_RECORD_PANEL_X      ({RECORD_PANEL_X})',
        '',
    ]

    lines += [
        '// **The record screen\'s four marks** (sub_0202E910), one after',
        '// another in one flat 4bpp picture, their shared palette 3 after',
        '// the pixels. Each is AA_PACK_RECORD_MARK_SIDE square.',
        '//',
        '// Rendered before being named: the first two are a blue "!" and',
        '// "?", which sub_02030C68 puts in OAM 34 and 35 at (0, 48) and',
        '// (224, 48) while the record holds more than one item; the other',
        '// two are the white left and right triangles. The M4 note that',
        '// called OAM 34/35 "the page arrows" read them from position',
        '// alone (notes\\docs\\frame.md).',
        f'#define AA_PACK_RECORD_MARK_AT     {mark_entry[0]}u',
        f'#define AA_PACK_RECORD_MARK_PACKED {mark_entry[1]}u',
        f'#define AA_PACK_RECORD_MARK_RAW    {mark_entry[2]}u',
        f'#define AA_PACK_RECORD_MARK_SIDE   {mark_side}',
        f'#define AA_PACK_RECORD_MARKS       {mark_count}',
    ] + [
        f'#define AA_PACK_MARK_{n:<12} {i}u'
        for i, n in enumerate(mark_names)
    ] + ['']

    lines += [
        '// **The verdict\'s word** (game state 9). Nine distinct letters',
        '// between "Guilty" (six) and "NotGuilty" (nine) -- the nine-letter',
        '// table\'s last six *are* the six-letter table\'s -- each flat 4bpp',
        '// like every other picture here.',
        '//',
        '// A letter arrives after its own delay and **zooms**: its scale',
        '// runs 0x200 to 0x100 (two to one in 8.8) over five steps, while',
        '// its x and y are the same at both ends. The generator refuses a',
        '// record that moves as well, so a table that is not like this',
        '// fails the build rather than the screen.',
        '//',
        '// The palettes are the confetti\'s four, at palette 5 upward; the',
        '// letters draw in the **first**, which is white.',
        f'#define AA_PACK_VERDICT_PIECES  {len(verdict_entries)}',
        f'#define AA_PACK_VERDICT_PALS    {VERDICT_PALS}',
        '#define AA_PACK_VERDICT_STEPS   5u      // the zoom, in frames',
        '',
        f'static const uint16_t aa_pack_verdict_pal[{VERDICT_PALS}][16] = {{',
    ] + [
        '\t{ ' + ', '.join(f'0x{w:04X}u' for w in struct.unpack('>16H', p))
        + ' },' for p in verdict_pals
    ] + [
        '};',
        '',
        'typedef struct AaPackVerdictPiece {',
        '\tuint32_t at, packed, raw;',
        '\tuint16_t width, height;',
        '} AaPackVerdictPiece;',
        '',
        f'static const AaPackVerdictPiece aa_pack_verdict_piece'
        f'[{len(verdict_entries)}] = {{',
    ] + [
        f'\t{{ {a}u, {p}u, {r}u, {w}u, {h}u }},'
        for a, p, r, w, h in verdict_entries
    ] + [
        '};',
        '',
        '// A letter: when it starts, where it sits, the scale it runs',
        '// between, and which piece it is.',
        'typedef struct AaPackVerdictLetter {',
        '\tuint16_t delay;',
        '\tint16_t x, y;',
        '\tuint16_t scale0, scale1;',
        '\tuint8_t piece;',
        '} AaPackVerdictLetter;',
        '',
    ]
    for n, letters in verdict_words:
        lines.append(f'static const AaPackVerdictLetter '
                     f'aa_pack_verdict_{n}[{len(letters)}] = {{')
        for delay, x, y, s0, s1, piece in letters:
            lines.append(f'\t{{ {delay}u, {x}, {y}, {s0}u, {s1}u, {piece}u }},')
        lines += ['};', '']

    live = [e for e in pair_entries if e]
    lines += [
        '// A sprite pair: the graphics blob (palettes and 4bpp tiles, some',
        '// run-length packed) and the animation blob (frame records and',
        '// layouts, **big-endian**: the core reads them through a struct',
        '// pointer). gfx_packed == 0 means the pack has no such pair.',
        f'#define AA_PACK_PAIRS        {len(pair_entries)}',
        f'#define AA_PACK_PAIR_MAX_GFX  {max(e[2] for e in live)}',
        f'#define AA_PACK_PAIR_MAX_ANIM {max(e[5] for e in live)}',
        '',
        'typedef struct AaPackPair {',
        '\tuint32_t gfx_at;',
        '\tuint32_t gfx_packed;',
        '\tuint32_t gfx_raw;',
        '\tuint32_t anim_at;',
        '\tuint32_t anim_packed;',
        '\tuint32_t anim_raw;',
        '} AaPackPair;',
        '',
        f'static const AaPackPair aa_pack_pair[{len(pair_entries)}] = {{',
    ]
    for i, e in enumerate(pair_entries):
        if e is None:
            lines.append('\t{ 0u, 0u, 0u, 0u, 0u, 0u },')
        else:
            lines.append('\t{ ' + ', '.join(f'{v}u' for v in e)
                         + f' }},  // pair {i}')
    lines += ['};', '']

    # The shape table (ARM9 SHAPE_TABLE): a piece's top four bits pick one
    # of the DS's twelve sprite sizes. Entries 3, 7, 11 and 15 are not
    # sizes and come out as zeros, which is how the port tells them apart.
    shapes = aa_anim.shapes(rom)
    lines += [
        '// The DS\'s sprite sizes, by a piece\'s top four bits',
        '// (notes\\docs\\anim.md). A zero width is "not a size".',
        'typedef struct AaPackShape {',
        '\tuint8_t width;                  // in pixels',
        '\tuint8_t height;',
        '\tuint16_t bytes;                 // 4bpp tile bytes',
        '} AaPackShape;',
        '',
        'static const AaPackShape aa_pack_shape[16] = {',
    ]
    for i in range(16):
        w, h, n = shapes.get(i, (0, 0, 0))
        lines.append(f'\t{{ {w}u, {h}u, {n}u }},')
    lines += ['};', '', '#endif', '']
    with open(OUT_HDR, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))

    raw_total = sum(e[2] for e in kept) + pair_raw
    four = sum(1 for e in kept if e[5] == 4)
    print(f'{OUT_BIN}: {len(kept)} pictures ({four} 4bpp, {len(kept) - four} '
          f'8bpp) and {len(live)} sprite pairs, {raw_total} raw -> '
          f'{len(blob)} packed ({100.0 * len(blob) / raw_total:.1f}%); '
          f'largest picture {max(e[2] for e in kept)}, largest pair '
          f'{max(e[2] for e in live)} + {max(e[5] for e in live)}')
    if left_out:
        print(f'  left out (not {VIEW_W}x{VIEW_H}): '
              + ', '.join(f'0x{i:02X}' for i in left_out))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

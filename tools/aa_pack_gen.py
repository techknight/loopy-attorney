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

A picture goes in at its own size when the port has a place for it --
256, 384 or 512 wide by 192, or 256x384 (`aa_pack_util.bake`, which
reads the width from the picture's flags).  A picture of any other shape,
or in the other archive format, is left out: its index entry is left
empty, so the port traps on one instead of drawing nonsense.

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
import aa_deflate                            # noqa: E402
import aa_census                             # noqa: E402
import aa_codec                              # noqa: E402
import aa_gfx                                # noqa: E402
from aa_arc import Archive                   # noqa: E402
from aa_pack_paste import paste_blocks       # noqa: E402
from aa_pack_util import (PAL_BASE, PAL_COLOURS, bake,   # noqa: E402,F401
                          bake_card, loopy_words, median_cut, nearest,
                          quantise)
# The three screens whose art is assembled rather than copied. Two of
# their constants are named in the header this writes, so they come
# across with the functions.
from aa_pack_screens import (RECORD_PANEL_X, VERDICT_PALS,  # noqa: E402
                             record_marks, record_panel, slide_strip,
                             verdict_word)
from aa_facts import facts                   # noqa: E402
from aa_mes import Script                    # noqa: E402
from aa_rom import Rom, RomError             # noqa: E402

GEN = os.path.join(REPO, 'src', 'aa_gen')
OUT_BIN = os.path.join(GEN, 'aa_pack.bin')
OUT_ASM = os.path.join(GEN, 'aa_pack.s')
OUT_HDR = os.path.join(GEN, 'aa_pack_gen.h')

VIEW_W, VIEW_H = 256, 192
# **The palette split and the picture bake live in tools/aa_pack_util.py**
# and are imported above. They moved there on 2026-09-22 so that
# tools/aa_census.py -- which is the one definition of the asset set, and
# so of the budget -- can charge the cartridge for what the cartridge
# actually stores rather than for what the DS does. It had been charging
# the DS's form, which over-counted the backgrounds by 140,626 bytes.
#
# The split is decisions D11 (192 colours, three banks) and D15 (176 and
# four), and aa_pack_util carries the reasoning beside the numbers.


def deflate(data):
    """The build's packer (tools/aa_deflate.py: zopfli when it is there)."""
    return aa_deflate.deflate(data)


def picture_ids(rom):
    """The background pictures cases 1-4 reach: the scripts' and the ones
    the general code loads by constant ID (tools/aa_census.py)."""
    script = Script(rom.file('/mes_all.bin'))
    first, last = aa_census.CASES_1_TO_4
    pictures, _slots, _objects, items = aa_census.referenced(
        script, range(first, last + 1))
    return sorted(pictures | set(aa_census.GENERAL_PICTURES)
                  | aa_census.check_pictures(rom, items))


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
# at y 57/119 (two) and y 44/88/132 (three).
#
# **Decision D14 fixes the whole view, and the answers get what is left.**
# The DS keeps the dialogue box up through a choice (ref-ds-touch-03.png:
# the nameplate and both lines of the question inside it, risen), and on
# one screen the box, the answers and the bar have to share 192 lines:
#
#     8..71     the box, the question inside it
#     72..168   the answers
#     168..192  "Select your answer"
#
# So a three-answer choice is 32 apart where the DS is 44, and **two
# answers no longer keep the original's own y** -- 57 is inside the box.
# They take the outer two slots of the same grid, so one grid serves both
# counts and the pair stays as far apart as the view allows.
#
# Decisions D13 and D14; DIFFERENCES.md carries both.
CHOICE_Y = {2: (72, 136), 3: (72, 104, 136)}
# The two edges the grid has to live between: the risen box's foot and the
# top of the bar. The box is drawn at 128 + dy and the banner's rise takes
# dy to -120 (src/aa_fx.c's BANNER_RISE), so it is 8..71; the bar is the
# original's own 168..192. Asserted rather than commented, because these
# are three numbers in three files and D13 already moved them once.
CHOICE_BOX_FOOT, CHOICE_BAR_TOP = 72, 168


def _check_choice_grid():
    for count, ys in sorted(CHOICE_Y.items()):
        if len(ys) != count:
            raise ValueError(f'CHOICE_Y[{count}] has {len(ys)} positions')
        if ys[0] < CHOICE_BOX_FOOT:
            raise ValueError(f'CHOICE_Y[{count}]: answer 0 at y {ys[0]} is '
                             f'under the box, which ends at '
                             f'{CHOICE_BOX_FOOT}')
        if ys[-1] + CHOICE_H > CHOICE_BAR_TOP:
            raise ValueError(f'CHOICE_Y[{count}]: answer {count - 1} ends at '
                             f'y {ys[-1] + CHOICE_H}, under the bar at '
                             f'{CHOICE_BAR_TOP}')
        for n in range(count - 1):
            if ys[n + 1] - ys[n] < CHOICE_H:
                raise ValueError(f'CHOICE_Y[{count}]: answers {n} and '
                                 f'{n + 1} overlap ({ys[n]}, {ys[n + 1]})')


_check_choice_grid()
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
    # **And the ones opcode 13 only shows** in its icon window, never
    # adding them (aa_census.icon_items): their icon is the window's
    # picture, and without it the window grows around nothing.
    from aa_mes import Script as _Script
    shown = aa_census.icon_items(_Script(rom.file('/mes_all.bin')),
                                 range(aa_census.CASES_1_TO_4[0],
                                       aa_census.CASES_1_TO_4[1] + 1))
    wanted = sorted(set(wanted) | seeded | shown)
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




# The investigation's two menus -- the Talk and Move labels and the
# Move thumbnails -- live in tools/aa_pack_menus.py, split out when
# this file passed the commit guard's 64 KB for the second time.
from aa_pack_menus import (LABEL_H, LABEL_PIXELS,  # noqa: E402,F401
                          LABEL_W, THUMB_FIXED_FIRST, THUMB_H,
                          THUMB_PIXELS, THUMB_W, label_blocks,
                          thumb_blocks)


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
# Its sixteen colours go in a bank the platform takes for the layer while
# the picture is up (platform/lp_anim.c, LP_AnimLayer2Bank): a fixed one
# here was the last of three banks, and became an object's when D15 made
# them four.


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
        baked = bake(rom, data, records[i], picture=i)
        if baked is not None:
            out.append((i, baked[0]))
    for pair, (gfx, anim) in sorted(pair_blobs(rom, data).items()):
        out.append((f'pair {pair} graphics', gfx))
        out.append((f'pair {pair} animations', anim))
    out.append(('gavel burst', gavel_payload(rom)[0]))
    for w in range(len(OVERLAYS)):
        out.append((f'overlay {w}', overlay_payload(rom, w)[0]))
    for n, _pic, _x, _y, _w, _h, payload in paste_blocks(rom, data, records)[0]:
        out.append((f'paste {n}', payload))
    for n, (kind, payload) in enumerate(item_blocks(rom)[0]):
        out.append((f'item block {n} ({kind})', payload))
    for n, payload in enumerate(choice_blocks(rom)[0]):
        out.append((f'choice block {n}', payload))
    out.append(('record panel', record_panel(rom)[0]))
    out.append(('closing card', bake_card(rom, data)[0]))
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
    # zopfli packs one blob at a time; the new ones first, on every core.
    if aa_deflate.ZOPFLI:
        aa_deflate.prefill(p for _n, p in payloads(rom))

    entries = [None] * len(records)
    blob = bytearray()
    left_out = []
    for i in wanted:
        if i >= len(records) or not records[i][0]:
            continue
        baked = bake(rom, data, records[i], picture=i)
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

    # The investigation's scene-detail pastes, after the overlays
    # (tools/aa_pack_paste.py).
    try:
        pastes, pastes_left = paste_blocks(rom, data, records)
    except ValueError as e:
        print(f'aa_pack_gen: pastes: {e}', file=sys.stderr)
        return 1
    paste_entries = []
    for n, pic, x, y, w, h, payload in pastes:
        pk = deflate(payload)
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: paste {n} does not round-trip', file=sys.stderr)
            return 1
        paste_entries.append((n, len(blob), len(pk), len(payload), pic, x, y, w, h))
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

    # **The investigation's two menus**, after the answers: the Talk
    # screen's topic labels and the Move screen's place labels, which are
    # the same 128 x 32 4bpp container at two bases (label_blocks).
    #
    # Each menu's labels are de-duplicated by pixels, because the game
    # repeats words -- 124 topics share 104 images between them -- and
    # each keeps its own index so a topic or place number still finds its
    # picture.
    menu_entries, menu_rows, menu_pals = {}, {}, {}
    script_for_places = Script(rom.file('/mes_all.bin'))
    first_sec, last_sec = aa_census.CASES_1_TO_4
    wanted = {
        'talk': (aa_census.TALK_LABELS, aa_census.talk_topics(rom)),
        'move': (aa_census.MOVE_LABELS,
                 aa_census.move_places(script_for_places,
                                       range(first_sec, last_sec + 1), rom)),
    }
    for name, (where, numbers) in sorted(wanted.items()):
        try:
            blks, rows, pal = label_blocks(data, where, numbers)
        except ValueError as e:
            print(f'aa_pack_gen: {name} labels: {e}', file=sys.stderr)
            return 1
        ents = []
        for n, payload in enumerate(blks):
            pk = deflate(payload)
            if zlib.decompress(pk, -15) != payload:
                print(f'aa_pack_gen: {name} label block {n} does not '
                      f'round-trip', file=sys.stderr)
                return 1
            ents.append((len(blob), len(pk), len(payload)))
            blob += pk
        menu_entries[name] = ents
        menu_rows[name] = rows
        menu_pals[name] = pal

    # The Move screen's thumbnails, at four bits (decision D10). The
    # three story-dependent swaps ride along, which is how the census
    # counts them too.
    try:
        thumb_blks, thumb_rows, thumb_pals = thumb_blocks(
            data, wanted['move'][1] | set(aa_census.MOVE_ALTERNATES))
    except ValueError as e:
        print(f'aa_pack_gen: thumbnails: {e}', file=sys.stderr)
        return 1
    thumb_entries = []
    for n, payload in enumerate(thumb_blks):
        pk = deflate(payload)
        if zlib.decompress(pk, -15) != payload:
            print(f'aa_pack_gen: thumbnail {n} does not round-trip',
                  file=sys.stderr)
            return 1
        thumb_entries.append((len(blob), len(pk)))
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

    # The closing card (game state 11): one more 8bpp picture, outside
    # the picture table (bake_card).
    try:
        card_payload, card_w, card_h, _card_bpp, card_colours = bake_card(rom, data)
    except ValueError as e:
        print(f'aa_pack_gen: {e}', file=sys.stderr)
        return 1
    card_pk = deflate(card_payload)
    if zlib.decompress(card_pk, -15) != card_payload:
        print('aa_pack_gen: the closing card does not round-trip', file=sys.stderr)
        return 1
    card_entry = (len(blob), len(card_pk), len(card_payload))
    blob += card_pk

    # The courtroom's slide strip (tools/aa_pack_screens.py), in place.
    strip = slide_strip(data)
    if strip is None:
        print('aa_pack_gen: the slide strip runs off /data.bin', file=sys.stderr)
        return 1
    # On a longword, so the slide's widening reads a tile row (four
    # bytes) in one access (platform/lp_scene.c, SlideWiden).
    blob += bytes(-len(blob) % 4)
    strip_entry = (len(blob), len(strip))
    blob += strip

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
        '// The gavel\'s burst is a full-screen 16-colour flash; the',
        '// platform picks its palette bank (platform/lp_anim.c), and',
        '// DIFFERENCES.md says what the port does instead of the DS\'s',
        '// additive blend.',
        f'#define AA_PACK_GAVEL_AT      {gavel_entry[0]}u',
        f'#define AA_PACK_GAVEL_PACKED  {gavel_entry[1]}u',
        f'#define AA_PACK_GAVEL_RAW     {gavel_entry[2]}u',
        f'#define AA_PACK_GAVEL_COLOURS {gavel_entry[3]}u',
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
        '// **The scene-detail pastes** (tools/aa_pack_paste.py): a block',
        '// pasted into a room\'s picture on a story flag (sub_0205D9BC),',
        '// flat, one byte a pixel, already in that picture\'s cartridge',
        '// indices. `record` is the DS table\'s row (AaPort_ScenePaste\'s',
        '// argument); a row that is not here is one the port left out.',
        f'#define AA_PACK_PASTES        {len(paste_entries)}',
        f'#define AA_PACK_PASTE_MAX_RAW {max(e[3] for e in paste_entries) if paste_entries else 0}',
        '',
        'typedef struct AaPackPaste {',
        '\tuint32_t at;',
        '\tuint32_t packed;',
        '\tuint16_t raw;',
        '\tuint8_t record;',
        '\tuint8_t picture;',
        '\tuint16_t x, y, w, h;',
        '} AaPackPaste;',
        '',
        f'static const AaPackPaste aa_pack_paste[{max(len(paste_entries), 1)}] = {{',
    ]
    for n, at, pk, raw, pic, x, y, w, h in paste_entries:
        lines.append(f'\t{{ {at}u, {pk}u, {raw}u, {n}u, {pic}u, {x}u, {y}u, {w}u, {h}u }},')
    if not paste_entries:
        lines.append('\t{ 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u },')
    lines += ['};', '']
    for n, why in pastes_left:
        print(f'aa_pack_gen: paste {n} left out: {why}')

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

    # **The investigation's two menus.** One shape, two bases, so one
    # struct and two tables -- and the palettes come out **five deep**
    # like the answers', which is the same finding in a second place:
    # these screens mark a selection by swapping the palette, not by
    # drawing a cursor on it (D15).
    lines += [
        '// **The investigation\'s menu labels**: the Talk screen\'s topic',
        '// labels and the Move screen\'s place labels, 128 x 32 at 4 bits,',
        '// de-duplicated by pixels because the game repeats words.',
        '//',
        '// Each menu carries **five** palettes, exactly as the choice',
        '// answers do (AA_PACK_CHOICE_PALS): the plate\'s states, with 1',
        '// the selected one. So these screens mark a selection the same',
        '// way -- a palette swap, not a cursor.',
        f'#define AA_PACK_LABEL_W    {LABEL_W}',
        f'#define AA_PACK_LABEL_H    {LABEL_H}',
        f'#define AA_PACK_LABEL_RAW  {LABEL_PIXELS}',
        '',
        'typedef struct AaPackLabel {',
        '\tuint32_t at;',
        '\tuint32_t packed;',
        '} AaPackLabel;',
        '',
        '// Which block a topic or place number uses. Sorted by number,',
        '// so a lookup is a search.',
        'typedef struct AaPackLabelOf {',
        '\tuint16_t number;',
        '\tuint16_t block;',
        '} AaPackLabelOf;',
        '',
    ]
    for name in sorted(menu_entries):
        up = name.upper()
        ents, rows, pal = (menu_entries[name], menu_rows[name],
                           menu_pals[name])
        pals = [pal[i:i + 32] for i in range(0, len(pal), 32)]
        lines += [
            f'#define AA_PACK_{up}_BLOCKS {len(ents)}u',
            f'#define AA_PACK_{up}_LABELS {len(rows)}u',
            f'#define AA_PACK_{up}_PALS   {len(pals)}u',
            '',
            f'static const uint16_t aa_pack_{name}_pal[{len(pals)}][16]'
            ' = {',
        ] + [
            '\t{ ' + ', '.join(f'0x{w:04X}u'
                               for w in struct.unpack('<16H', p)) + ' },'
            for p in pals
        ] + [
            '};',
            '',
            f'static const AaPackLabel aa_pack_{name}_block'
            f'[{len(ents)}] = {{',
        ]
        for at_, pk, _raw in ents:
            lines.append(f'\t{{ {at_}u, {pk}u }},')
        lines += [
            '};',
            '',
            f'static const AaPackLabelOf aa_pack_{name}_of'
            f'[{len(rows)}] = {{',
        ]
        for number, block in rows:
            lines.append(f'\t{{ {number}u, {block}u }},')
        lines += ['};', '']

    # The thumbnails, which unlike the labels keep **a palette each**:
    # they are photographs of rooms re-quantised one at a time, so
    # sixteen colours chosen for one are wrong for the next.
    lines += [
        '// **The Move screen\'s thumbnails**, 128 x 128, taken from the',
        '// DS\'s 8 bits to 4 (weighted k-means, aa_census) -- decision D10, signed off',
        '// 2026-09-21, and the one asset reduction in the menus.',
        '// A palette each, because each is quantised on its own pixels.',
        '// Numbers 0x100 and up are the three the screen always wants',
        '// (thumb1d/e/f), which have no place number of their own.',
        f'#define AA_PACK_THUMB_W      {THUMB_W}',
        f'#define AA_PACK_THUMB_H      {THUMB_H}',
        f'#define AA_PACK_THUMB_RAW    {THUMB_PIXELS}',
        f'#define AA_PACK_THUMB_BLOCKS {len(thumb_entries)}u',
        f'#define AA_PACK_THUMBS       {len(thumb_rows)}u',
        # **No AA_PACK_THUMB_FIXED.** It was emitted while the three
        # fixed thumbnails were briefly baked, and a constant that names
        # data the pack does not carry is a trap: a caller would ask for
        # it, get an error, and have nothing to tell them why.
        '',
        f'static const AaPackLabel aa_pack_thumb_block'
        f'[{len(thumb_entries)}] = {{',
    ]
    for at_, pk in thumb_entries:
        lines.append(f'\t{{ {at_}u, {pk}u }},')
    lines += [
        '};',
        '',
        f'static const uint16_t aa_pack_thumb_pal[{len(thumb_pals)}][16]'
        ' = {',
    ] + [
        '\t{ ' + ', '.join(f'0x{w:04X}u' for w in struct.unpack('<16H', p))
        + ' },' for p in thumb_pals
    ] + [
        '};',
        '',
        f'static const AaPackLabelOf aa_pack_thumb_of'
        f'[{len(thumb_rows)}] = {{',
    ]
    for number, block in thumb_rows:
        lines.append(f'\t{{ {number}u, {block}u }},')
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
        '// The closing card (game state 11, sub_02026EA0): the title logo',
        '// over black, 8bpp with its palette after the pixels, quantised',
        '// to the picture range like the rest.',
        f'#define AA_PACK_CARD_AT      {card_entry[0]}u',
        f'#define AA_PACK_CARD_PACKED  {card_entry[1]}u',
        f'#define AA_PACK_CARD_RAW     {card_entry[2]}u',
        f'#define AA_PACK_CARD_W       {card_w}',
        f'#define AA_PACK_CARD_H       {card_h}',
        f'#define AA_PACK_CARD_COLOURS {card_colours}',
        '',
        '// The courtroom\'s slide strip: a 0x20-byte palette in the Loopy\'s',
        '// words, then 24 rows of 81 4bpp tiles (648 x 192) as the DS has',
        '// them, read in place.',
        f'#define AA_PACK_STRIP_AT     {strip_entry[0]}u',
        f'#define AA_PACK_STRIP_LEN    {strip_entry[1]}u',
        '#define AA_PACK_STRIP_COLS   81u',
        '#define AA_PACK_STRIP_ROWS   24u',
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

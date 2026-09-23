#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The investigation's two menus, baked.

Split out of tools/aa_pack_gen.py when that file passed the commit
guard's 64 KB for the second time -- tools/aa_pack_screens.py is the
first split, and took the three screen generators for the same reason.

What is here is the Talk screen's topic labels, the Move screen's place
labels and the Move screen's thumbnails. They belong together because
the first two are **one format at two bases** and the third is the only
8-bit art among them.
"""
import struct

import aa_census


def loopy_palette(pal):
    """A DS palette (little-endian words, blue in the high five bits) ->
    the same words with the Loopy's order, red in the high five
    (include/loopy/macros.h RGB555), still little-endian for the
    generator's `<16H` read. The pictures' palettes go through
    aa_pack_util.loopy_words; these are emitted as C constants and
    were not converted until 2026-09-23, when the Move screen's
    thumbnail came up orange where the DS has blue."""
    out = bytearray()
    for w in struct.unpack(f'<{len(pal) // 2}H', pal):
        r, g, b = w & 31, (w >> 5) & 31, (w >> 10) & 31
        out += struct.pack('<H', (r << 10) | (g << 5) | b)
    return bytes(out)


# -- the investigation's menu labels ----------------------------------------
#
# The Talk screen's topic labels and the Move screen's place labels are
# **the same thing twice**: plain arrays of containers at a fixed base
# and stride, 128 x 32 at 4 bits, English and Japanese stored separately
# (tools/aa_census.py has the addresses and how they were found).
#
# Only the ones cases 1-4 reach are baked, and the census already knows
# which: the topics come from the tables each investigation section
# installs, the places from opcode 33's own arguments. That counting is
# what took decision D10's two menus from a bound to a measurement, so it
# is reused rather than repeated here.
LABEL_W, LABEL_H = 128, 32
LABEL_PIXELS = LABEL_W * LABEL_H // 2           # 0x800, 4 bits a pixel


def label_blocks(data, where, numbers):
    """-> (blocks, [(number, block index)], palette) for one menu's labels.

    De-duplicated by pixels, because two places or two topics can carry
    the same words; the index keeps each number's way in.
    """
    base, stride = where
    blocks, index, rows = [], {}, []
    palette = None

    for n in sorted(numbers):
        fmt, w, h, bits, px, pal = aa_census.container(data, base + n * stride)
        if (w, h, bits) != (LABEL_W, LABEL_H, 4):
            raise ValueError(f'label {n}: {w}x{h} at {bits} bits, not '
                             f'{LABEL_W}x{LABEL_H} at 4')
        if len(px) != LABEL_PIXELS:
            raise ValueError(f'label {n}: {len(px):#x} pixel bytes, not '
                             f'{LABEL_PIXELS:#x}')
        # **Every label shares one palette**, the way the choice blocks
        # do -- asserted rather than assumed, so a label that does not
        # comes out as an error and not as a wrong picture.
        if palette is None:
            palette = pal
        elif pal != palette:
            raise ValueError(f'label {n} has a palette of its own; the '
                             f'port stores one for the menu')
        if px not in index:
            index[px] = len(blocks)
            blocks.append(px)
        rows.append((n, index[px]))
    return blocks, rows, loopy_palette(palette)


# The Move screen's thumbnails: 128 x 128 at **8** bits, the only
# 8-bit art in the investigation's menus, and the reason decision D10
# exists. The user signed off taking them to sixteen colours by median
# cut on 2026-09-21 (DIFFERENCES.md, Cartridge), and
# aa_census._to_four_bits is the code that does it -- reused here rather
# than written again, so the budget's number and the cartridge's bytes
# come from one converter.
THUMB_W, THUMB_H = 128, 128
THUMB_PIXELS = THUMB_W * THUMB_H // 2           # 0x2000 once it is 4bpp
# Where the three fixed ones (thumb1d/e/f) would be numbered if they were
# baked -- past anything the place table can hold. Kept because the
# scratch tools that render them use it, and because when their pixel
# order is read this is where they go back.
THUMB_FIXED_FIRST = 0x100


def thumb_blocks(data, numbers):
    """-> (blocks, [(number, block)], palettes) for the place thumbnails.

    Each keeps **its own** palette, unlike the labels: these are
    photographs of rooms, re-quantised one at a time, so sixteen colours
    chosen for one room are wrong for the next.
    """
    base, stride = aa_census.MOVE_THUMBS
    blocks, pals, index, rows = [], [], {}, []

    def add(number, at):
        fmt, w, h, bits, px, pal = aa_census.container(data, at)
        if (w, h) != (THUMB_W, THUMB_H):
            raise ValueError(f'thumbnail {number}: {w}x{h}, not '
                             f'{THUMB_W}x{THUMB_H}')
        # **The table's are 8 bits and the three fixed ones are 4.** Two
        # container formats, 4 and 3, and the depth says which -- so the
        # fixed three need no conversion at all: they are already the
        # sixteen colours decision D10 takes the others down to.
        if bits == 8:
            px, pal = aa_census._to_four_bits(w, h, px, pal)
        elif bits != 4:
            raise ValueError(f'thumbnail {number}: {bits} bits, not 8 or 4')
        if len(px) != THUMB_PIXELS:
            raise ValueError(f'thumbnail {number}: {len(px):#x} bytes at '
                             f'4 bits, not {THUMB_PIXELS:#x}')
        key = (px, pal)
        if key not in index:
            index[key] = len(blocks)
            blocks.append(px)
            pals.append(pal)
        rows.append((number, index[key]))

    for n in sorted(numbers):
        add(n, base + n * stride)
    # **The three fixed ones (thumb1d/e/f) are still NOT baked**, and the
    # second attempt at them is worth recording because it looked right.
    #
    # Their containers are **format 3, four bits**: 8,192 texel bytes for
    # 128 x 128 and a 32-byte palette, against the table's format 4,
    # 16,384 and 512. The byte count is exactly a 4bpp 128 x 128, so the
    # *size* is settled -- and the census counts it correctly now.
    #
    # The **order** is not. Baked as linear 4bpp rows they render as
    # noise (screenshots\m6-thumbnails.png, blocks 19-21 against
    # eighteen good rooms); de-tiled at 16 tiles across, the way every
    # other 4bpp picture in this ROM is stored, they render as noise
    # again (m6-fixed-tiled.png). Two formats tried, two failures, so
    # the guessing stops here: the port would rather have no picture
    # than a wrong one, and nothing in the port asks for these yet.
    return blocks, rows, [loopy_palette(p) for p in pals]



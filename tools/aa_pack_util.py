#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""What every pack generator needs: the Loopy's colour word.

Split out of tools/aa_pack_gen.py when that file passed the commit
guard's 64 KB, so that tools/aa_pack_screens.py could take the three
screen generators without importing back into it.
"""
import struct


def loopy_words(colours):
    """(r, g, b) in 0..31 -> the Loopy's r<<10|g<<5|b, as big-endian
    halfwords: the SH-1's own order, so the port reads them straight."""
    out = bytearray()
    for r, g, b in colours:
        out += struct.pack('>H', (r << 10) | (g << 5) | b)
    return bytes(out)

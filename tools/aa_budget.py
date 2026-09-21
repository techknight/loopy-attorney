#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Does the game still fit the cartridge?

    python3 tools/aa_budget.py            # the table
    python3 tools/aa_budget.py --check    # the same; exit status 1 if over

The Loopy's cartridge window is 4,194,304 bytes and the whole game, cases
1-4, has to fit it.  Until the build packs real assets into a ROM, this
adds up what it can measure -- every asset the census names (tools/
aa_census.py), packed as raw DEFLATE the way the cartridge will store it --
and what it cannot yet, as reserves stated here in the open:

  code        the program, the platform layer, the sound library, the decoder
  audio       note data for the music cases 1-4 play, and the instrument and
              gesture maps (no samples: the Loopy's synth plays notes only)
  interface   the fixed interface pieces the general code reads by constant
              offset.  Set at 131,072 from an early measurement, and since
              accounted for almost exactly: 100,837 for the reads that go
              through the two copy routines, and 29,963 for the containers
              the touch-screen module names in the 732 KB gap at
              0x0251CA68 (the investigation's command plates, the
              episode-select titles).  130,800 of 131,072 -- so this
              reserve has no slack left in it.

A reserve is replaced by a measurement as soon as the thing exists.  The
ROM the build produces is checked too, when there is one.
"""
import os
import sys
import zlib

import aa_census
from aa_rom import Rom, RomError

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)

CARTRIDGE = 4 * 1024 * 1024

# How far two deflate implementations disagree on this same census, which
# is the precision the figures below actually have.  Measured 2026-09-21:
# WSL's python3 (zlib 1.3) totals 4,414,165 and Windows' (zlib-ng 1.3.1)
# totals 4,413,103, from the same code, the same ROM and the same run.
# That is bigger than the margin decision D10 turns on -- 401 over one way
# against 661 inside the other -- so the sign of a margin this small is a
# fact about the compressor, not about the assets.
ZLIB_SPREAD = 1062

# Decision D10, signed off by the user on 2026-09-21.  All three measured
# reductions are **taken**, and each has its entry in DIFFERENCES.md:
#
#   thumbnails at 4 bits   the Move screen's thumbnails were the game's
#                          only 8-bit pictures.  aa_census re-quantises
#                          them to sixteen colours by median cut and packs
#                          them at 4 bits, counting the saving rather than
#                          remembering it, so it moves if the counting
#                          does.  Measured as implemented: 174,675 -> 49,675
#                          over the twenty-two thumbnails, a saving of
#                          125,000 -- more than the 106,967 the decision was
#                          taken on, because this also covers the three
#                          fixed ones and drops their palettes from 512
#                          bytes to 32.  The quality cost is in
#                          screenshots/m1-thumbnails-8bit-vs-4bit.png,
#                          rendered by the same code.
#   the GBA cartridge      pictures 0xDA and 0xDB, dropped from
#     screens              GENERAL_PICTURES.  sub_020685C8 looks for maker
#                          "08" and game code "ASBJ" in the second slot;
#                          the Loopy has no second slot, so the port could
#                          never show them.
#   audio re-baked         the reserve was 157,286 for note data and the
#                          instrument and gesture maps.  tools/aa_sseq.py
#                          --bake measures cases 1-4's 28 tracks and 56
#                          effects at 99,833, which is what is reserved
#                          now.
#
# **The maps are measured too, and listed separately below.**  They were
# M7's open number and came to 1,634 bytes: see tools/aa_sseq.py --maps.
# What is still open is not their size but their contents -- which preset
# stands for which program, and how each phrase goes -- which is authoring
# by ear, not counting.

RESERVES = (
    ('code (reserve)', 262144),
    ('audio (note data, measured)', 99833),
    # Measured 2026-09-21 by tools/aa_sseq.py --maps, which was M7's open
    # number: 50 bytes of instrument map (the 25 programs the music
    # selects, each a uPD937 preset) and 1,584 of gesture map (the 48 a
    # sampled effect selects, each a short authored phrase).  The effects'
    # own note data is already in the 99,833 above -- every effect in the
    # census is an SSEQ -- so this is only what a program *sounds like*.
    ('audio (instrument and gesture maps)', 1634),
    ('interface pieces (reserve)', 131072),
)


def deflate(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return len(c.compress(data) + c.flush())


def main(argv):
    if argv not in ([], ['--check']):
        print('usage: aa_budget.py [--check]', file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_budget: {e}', file=sys.stderr)
        return 1
    rows = [(name, sum(deflate(b) for b in blobs))
            for name, blobs, _ds in aa_census.classes(rom)]
    rows += list(RESERVES)
    total = sum(size for _, size in rows)
    for name, size in rows:
        print(f'  {name:30s}{size:10d}')
    print(f'  {"total":30s}{total:10d}  ({100.0 * total / CARTRIDGE:.1f}% of '
          f'{CARTRIDGE}; {CARTRIDGE - total:+d} to spare)')
    print(f'  {"":30s}{"":10s}  packed by zlib '
          f'{zlib.ZLIB_RUNTIME_VERSION}')
    over = total > CARTRIDGE

    margin = CARTRIDGE - total
    print(f'\n  decision D10 is signed off and all three reductions are '
          f'taken above')
    print(f'  (DIFFERENCES.md): the thumbnails at 4 bits, the GBA cartridge '
          f'screens')
    print(f'  dropped, and the audio reserve down to the measured note '
          f'data.')
    print(f'  The instrument and gesture maps are counted too '
          f'(aa_sseq.py --maps).')
    print(f'  What is open is their contents, not their size: which preset '
          f'stands for')
    print(f'  which program, and how each phrase goes, are authoring by '
          f'ear.')
    if abs(margin) < ZLIB_SPREAD:
        print(f'\n  And {abs(margin)} is smaller than the difference '
              f'between two deflates')
        print(f'  ({ZLIB_SPREAD} bytes between zlib 1.3 and zlib-ng 1.3.1 on '
              f'this same census),')
        print(f"  so at this margin only the build's own packer settles the "
              f'sign.')

    built = os.path.join(REPO, 'LoopyAttorney.bin')
    if os.path.exists(built):
        size = os.path.getsize(built)
        print(f'  the ROM as built: {size} bytes')
        over = over or size > CARTRIDGE

    if over:
        print('aa_budget: OVER the cartridge', file=sys.stderr)
    return 1 if over and argv == ['--check'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

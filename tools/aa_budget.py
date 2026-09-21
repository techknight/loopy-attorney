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

# Reductions that have been measured but NOT taken: asset reductions are
# the user's to sign off (decision D10), so nothing here is subtracted
# from the total.  They are printed under it so the decision can be seen
# whole, with the measurement beside it.
#
#   thumbnails at 4 bits   the Move screen's nineteen 128x128 thumbnails
#                          are the game's only 8-bit pictures; re-quantised
#                          to sixteen colours by median cut they come to
#                          56,618 against 163,585.  The quality cost is in
#                          screenshots/m1-thumbnails-8bit-vs-4bit.png.
#   the GBA cartridge      pictures 0xDA and 0xDB, which offer to unlock
#     screens              every episode when a Gyakuten Saiban Game Boy
#                          Advance cartridge is in the second slot.  They
#                          are in Japanese even in the USA image, and the
#                          Loopy has no second slot, so the port cannot
#                          reach them at all.
#   audio re-baked         the reserve is 157,286 for note data and the
#                          instrument and gesture maps.  The note data
#                          measured (tools/aa_sseq.py --bake) is 99,833
#                          for cases 1-4's 28 tracks and 56 effects, so
#                          57,453 of the reserve is left for the maps.
#                          That is the saving IF the maps are small; the
#                          bake proper is M7 and will say.  Listed last
#                          because it is the least certain of the three.
LEVERS = (
    ('thumbnails at 4 bits', 106967),
    ('the GBA cartridge screens', 55040),
    ('audio re-baked, if the maps are small', 57453),
)

RESERVES = (
    ('code (reserve)', 262144),
    ('audio (reserve)', 157286),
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

    if over:
        left = total - CARTRIDGE
        print(f'\n  measured but not taken (decision D10; nothing above '
              f'includes these):')
        for name, size in LEVERS:
            left -= size
            print(f'    less {name:34s}{size:9d}   ->{left:9d} over')
        if left > 0:
            print(f'    still {left} over. The code reserve (262144) is the '
                  f'only one left.')
        else:
            print(f'    inside the cartridge, by {-left}. It is a thin '
                  f'margin and the audio')
            print(f'    lever is an estimate -- the instrument and gesture '
                  f'maps are not measured')
            print(f'    yet (M7), and they come out of the same 57,453.')
        if abs(left) < ZLIB_SPREAD:
            print(f'\n    {abs(left)} is smaller than the difference '
                  f'between two deflates. The same')
            print(f'    census totals 4,414,165 under WSL (zlib 1.3) and '
                  f'4,413,103 under Windows')
            print(f'    (zlib-ng 1.3.1): {ZLIB_SPREAD} bytes apart, 401 over '
                  f'against 661 inside,')
            print(f'    from nothing but the compressor. At this margin only '
                  f"the build's own")
            print(f'    packer settles it.')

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

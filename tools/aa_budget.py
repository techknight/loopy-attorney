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
    over = total > CARTRIDGE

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

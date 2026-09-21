#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the cartridge's decoder (src/aa_inflate.c) against the real assets.

    python3 tools/aa_pack_check.py          # run where ./aahost runs (WSL)

Builds the asset set the census uses (tools/aa_census.py: cases 1-4),
packs every asset as raw DEFLATE with zlib, writes them to a container
under build/ (the game's data: never committed), has the host harness
unpack each one with the C decoder (`aahost inflate`), and compares every
result's length and FNV-1a hash with what was packed.

The container: u32 count, then per asset u32 packed length, u32 unpacked
length, the packed bytes; all little-endian.
"""
import os
import struct
import subprocess
import sys
import zlib

import aa_census
from aa_mes import Script
from aa_rom import Rom, RomError

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


def fnv1a(data):
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def deflate(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return c.compress(data) + c.flush()


def assets(rom):
    data = rom.file('/data.bin')
    script = Script(rom.file('/mes_all.bin'))
    sections = range(0, 17)
    pictures, slots, objects, items = aa_census.referenced(script, sections)
    named = aa_census.pair_numbers(rom, slots, objects)
    out = []
    out += aa_census.picture_blobs(rom, data, pictures)[0]
    out += aa_census.picture_blobs(
        rom, data, set(aa_census.GENERAL_PICTURES) - pictures)[0]
    out += aa_census.pair_blobs(data, named)
    out += aa_census.pair_blobs(
        data, aa_census.pair_numbers(rom, (), aa_census.GENERAL_OBJECTS) - named)
    out += aa_census.item_blobs(rom, data, items)[0]
    out += [script.raw(s) for s in sections]
    return out


def main():
    harness = os.path.join(REPO, 'aahost')
    if not os.path.exists(harness):
        print('aa_pack_check: ./aahost is missing; make -f Makefile.host',
              file=sys.stderr)
        return 1
    try:
        blobs = assets(Rom.open())
    except RomError as e:
        print(f'aa_pack_check: {e}', file=sys.stderr)
        return 1
    packed = [deflate(b) for b in blobs]
    os.makedirs(os.path.join(REPO, 'build'), exist_ok=True)
    path = os.path.join(REPO, 'build', 'pack_check.bin')
    with open(path, 'wb') as fh:
        fh.write(struct.pack('<I', len(blobs)))
        for raw, pk in zip(blobs, packed):
            fh.write(struct.pack('<2I', len(pk), len(raw)))
            fh.write(pk)
    want = [f'{i} {len(raw)} {fnv1a(raw):08x}' for i, raw in enumerate(blobs)]
    failed = False
    # Both of the decoder's inner-loop variants (src/aa_inflate.c).
    for variant, extra in (('2 (default)', []), ('1 (alt)', ['alt'])):
        run = subprocess.run([harness, 'inflate', path] + extra,
                             capture_output=True, text=True)
        lines = run.stdout.split('\n')
        bad = 0
        for i, line in enumerate(want):
            got = lines[i] if i < len(lines) else '(no output)'
            if got != line:
                bad += 1
                if bad <= 10:
                    print(f'variant {variant}, asset {i}: decoder says '
                          f'"{got}", expected "{line}"')
        if run.stderr:
            print(run.stderr.strip())
        print(f'aa_pack_check: variant {variant}: {len(blobs) - bad} of '
              f'{len(blobs)} assets unpack identically '
              f'({sum(len(b) for b in blobs)} bytes raw, '
              f'{sum(len(p) for p in packed)} packed); harness exit '
              f'{run.returncode}')
        failed = failed or bad != 0 or run.returncode != 0
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())

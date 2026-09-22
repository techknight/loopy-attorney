#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write src/aa_gen/aa_script_gen.h: the English script, packed.

    python3 tools/aa_script_gen.py

Sections 0-16 are cases 1-4 (tools/aa_census.py). Each is packed as raw
DEFLATE -- the format src/aa_inflate.c decodes, and the one
tools/aa_pack_check.py verifies the decoder against over the whole asset
set -- and the lot goes in one array with an index beside it.

The script is the first thing the cartridge has to carry that the port
cannot generate a table for: the VM walks the real bytes. It packs to
about a quarter of its size, which is what makes that affordable:

    1,992,802 raw -> 473,012 deflated (23.7%)

Two sizes come out with it, because the Loopy has to declare its buffers
at compile time: the resident section's unpacked length (section 0, which
is always loaded) and the largest section's, for whichever part is
current.

The output is the game's data: it goes under src/aa_gen/, which is never
committed, and carries the stamp the commit guard refuses.
"""
import os
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

from aa_rom import Rom, RomError            # noqa: E402
from aa_script import Script                # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_script_gen.h')

SECTIONS = 17                   # 0-16: cases 1-4
RESIDENT = 0                    # the section the VM always has loaded


def deflate(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return c.compress(data) + c.flush()


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        script = Script(Rom.open().file('/mes_all.bin'))
    except RomError as e:
        print(f'aa_script_gen: {e}', file=sys.stderr)
        return 1

    raws = [script.raw(n) for n in range(SECTIONS)]
    packs = [deflate(b) for b in raws]
    blob = b''.join(packs)

    # Every section must come back out: the decoder is checked elsewhere,
    # but a generator that emits something it has not round-tripped is
    # how a bad table reaches the cartridge.
    at = 0
    for n, (raw, pk) in enumerate(zip(raws, packs)):
        if zlib.decompress(blob[at:at + len(pk)], -15) != raw:
            print(f'aa_script_gen: section {n} does not round-trip',
                  file=sys.stderr)
            return 1
        at += len(pk)

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_script_gen.py.',
        '',
        '#ifndef __AA_SCRIPT_GEN_H__',
        '#define __AA_SCRIPT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_SCRIPT_SECTIONS     {SECTIONS}',
        f'#define AA_SCRIPT_RESIDENT     {RESIDENT}',
        f'#define AA_SCRIPT_RESIDENT_RAW {len(raws[RESIDENT])}',
        f'#define AA_SCRIPT_MAX_RAW      {max(len(b) for b in raws)}',
        f'#define AA_SCRIPT_PACKED_BYTES {len(blob)}',
        '',
        '// offset into aa_script_packed, packed length, unpacked length',
        'typedef struct AaScriptSection {',
        '\tuint32_t at;',
        '\tuint32_t packed;',
        '\tuint32_t raw;',
        '} AaScriptSection;',
        '',
        f'static const AaScriptSection aa_script_index[{SECTIONS}] = {{',
    ]
    at = 0
    for n, (raw, pk) in enumerate(zip(raws, packs)):
        lines.append(f'\t{{ {at}u, {len(pk)}u, {len(raw)}u }},  // section {n}')
        at += len(pk)
    lines += ['};', '']

    lines.append(f'static const uint8_t aa_script_packed[{len(blob)}] = {{')
    for i in range(0, len(blob), 16):
        lines.append('\t' + ''.join('0x%02X,' % b for b in blob[i:i + 16]))
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {SECTIONS} sections, {sum(len(b) for b in raws)} raw -> '
          f'{len(blob)} packed ({100.0 * len(blob) / sum(len(b) for b in raws):.1f}%), '
          f'largest raw {max(len(b) for b in raws)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

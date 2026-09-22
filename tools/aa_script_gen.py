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
import struct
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


def to_sh1(raw):
    """A section in the SH-1's byte order.

    The VM reads a section's table with Read32, which copies bytes into a
    uint32_t **in native order**, and reads tokens through a
    `const uint16_t *`. Both are correct on the little-endian host and
    both come out byte-swapped on the big-endian SH-1 -- so the cartridge
    needs the data swapped, which `notes\\todo.md` has said all along
    ("sections in the SH-1's byte order (u32 table, u16 tokens) for the
    cartridge; the host reads the ROM's little-endian dump directly").

    Skipping it cost a long hunt: the VM read a token of 0xA473, took it
    for glyph 41,971, found no bitmap for it and drew nothing -- while
    every counter said the text path was running.

    The layout, checked on all seventeen sections: a u32 message count, a
    u32 table of `count` entries (message offsets, and labels, which are
    packed words rather than plain offsets), then u16 tokens. The table
    ends at 4 + 4 * count, which is exactly the lowest message offset in
    every section, and every section's length is even.
    """
    return _swap(raw, '<I')


def from_sh1(raw):
    """The inverse: a big-endian section back to the host's order. Used
    only to check the swap moved nothing it should not have."""
    return _swap(raw, '>I')


def _swap(raw, count_fmt):
    count = struct.unpack_from(count_fmt, raw, 0)[0]
    table_end = 4 + 4 * count
    if table_end > len(raw) or len(raw) % 2:
        raise ValueError('section layout is not as expected')
    out = bytearray(raw)
    for at in range(0, table_end, 4):
        out[at:at + 4] = raw[at:at + 4][::-1]
    for at in range(table_end, len(raw), 2):
        out[at:at + 2] = raw[at:at + 2][::-1]
    return bytes(out)


def main(argv):
    if argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    try:
        script = Script(Rom.open().file('/mes_all.bin'))
    except RomError as e:
        print(f'aa_script_gen: {e}', file=sys.stderr)
        return 1

    little = [script.raw(n) for n in range(SECTIONS)]
    raws = [to_sh1(b) for b in little]          # the cartridge is big-endian
    packs = [deflate(b) for b in raws]
    blob = b''.join(packs)

    # Every section must come back out: the decoder is checked elsewhere,
    # but a generator that emits something it has not round-tripped is
    # how a bad table reaches the cartridge.
    at = 0
    for n, (raw, pk, orig) in enumerate(zip(raws, packs, little)):
        got = zlib.decompress(blob[at:at + len(pk)], -15)
        if got != raw:
            print(f'aa_script_gen: section {n} does not round-trip',
                  file=sys.stderr)
            return 1
        # And the swap is its own inverse, so this proves no byte moved
        # that should not have.
        if from_sh1(got) != orig:
            print(f'aa_script_gen: section {n} does not swap back',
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

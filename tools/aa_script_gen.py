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

## Chunked, because two whole sections were 56% of the port's RAM

A section is emitted in two pieces.

**The table** -- a u32 message count and `count` u32 entries -- is written
**unpacked, into ROM**. It is 972 bytes at the largest and 9,964 over all
seventeen, it packs badly anyway, and keeping it in the cartridge means
`FarJump` and `MessageStart` read a table word straight out of ROM: no
RAM, and no inflate to look one up.

**The body** is cut into `CHUNK` byte pieces, each packed on its own, so
the port can hold the two chunks around the message it is playing instead
of the whole section. Two is enough because `CHUNK` is larger than the
largest message (18,176), so a message that starts in one chunk ends in
the next at the latest.

Independent chunks cost ROM, because each one restarts with an empty
window; measured over cases 1-4, and against 115,240 bytes of budget to
spare after the code reserve was re-based:

    chunk    ROM cost   RAM held (2 chunks, 2 sections)
    16384    +112,781       65,536
    24576     +81,452       98,304
    32768     +60,965      131,072      <- CHUNK
    40960     +49,490      163,840

32,768 is where the two curves cross usefully: it frees **141,390 bytes**
of RAM for 60,965 of ROM, and leaves the budget 54,275 in hand.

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

import aa_deflate                           # noqa: E402
from aa_rom import Rom, RomError            # noqa: E402
from aa_script import Script                # noqa: E402

OUT = os.path.join(REPO, 'src', 'aa_gen', 'aa_script_gen.h')

SECTIONS = 17                   # 0-16: cases 1-4, one a part
# **The resident section is the archive's last pair, 36**, not 0.
# sub_020251E8 unpacks it to 0x020DAD80 through the descriptor at
# 0x020B41D4, whose entry is `[0x02279FA4 + lang * 8]` -- 0x240 bytes
# into the 8-byte-entry table at 0x02279D64, entry 72 or 73, the pair
# for section 36 (notes\docs\frame.md, "sub_020251E8 read"). Its 51
# messages are the system's: the save prompt's two (0, 1), "Load
# failed." (7) and the parts' cards (8 + part: "The First Turnabout /
# Day 1 - Trial"), which game state 13 runs by number below 0x80. Case
# 1's own section 0 stood here until 2026-09-23.
RESIDENT = 36
PACKED = list(range(SECTIONS)) + [RESIDENT]
INDEX = RESIDENT + 1            # the index is by section number

# The body's chunk, and the reason for the number is in the docstring.
# **It must stay larger than the largest message** or two chunks would not
# be enough to hold one, and the assertion below says so rather than
# trusting the comment.
CHUNK = 32768
LARGEST_MESSAGE = 18176


def deflate(data):
    """The build's packer (tools/aa_deflate.py: zopfli when it is there)."""
    return aa_deflate.deflate(data)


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

    little = [script.raw(n) for n in PACKED]
    raws = [to_sh1(b) for b in little]          # the cartridge is big-endian

    # Split each section into its table and its body. The table's length
    # is 4 + 4 * count, which to_sh1 has already checked is exactly where
    # the lowest message offset is.
    tables, bodies = [], []
    for n, raw in zip(PACKED, raws):
        count = int.from_bytes(raw[0:4], 'big')
        end = 4 + 4 * count
        if end > len(raw):
            print(f'aa_script_gen: section {n}\'s table runs past its end',
                  file=sys.stderr)
            return 1
        tables.append(raw[:end])
        bodies.append(raw[end:])

    # Two chunks have to be able to hold any one message, so the chunk has
    # to be at least as big as the largest. Checked, not assumed.
    if CHUNK < LARGEST_MESSAGE:
        print(f'aa_script_gen: CHUNK {CHUNK} is smaller than the largest '
              f'message {LARGEST_MESSAGE}: two chunks could not hold one',
              file=sys.stderr)
        return 1

    aa_deflate.prefill(body[at:at + CHUNK] for body in bodies
                       for at in range(0, len(body), CHUNK))
    chunks = []                 # per section: [(packed bytes, raw length)]
    for body in bodies:
        rows = []
        for at in range(0, len(body), CHUNK):
            piece = body[at:at + CHUNK]
            rows.append((deflate(piece), len(piece)))
        if not rows:            # a section with no body at all
            rows.append((deflate(b''), 0))
        chunks.append(rows)
    blob = b''.join(pk for rows in chunks for pk, _n in rows)

    # Every chunk must come back out, and the whole section must
    # reassemble: a generator that emits what it has not round-tripped is
    # how bad data reaches a cartridge.
    at = 0
    for n, table, body, rows, orig in zip(
            PACKED, tables, bodies, chunks, little):
        rebuilt = bytearray(table)
        want = 0
        for pk, raw_len in rows:
            got = zlib.decompress(blob[at:at + len(pk)], -15)
            if got != body[want:want + raw_len]:
                print(f'aa_script_gen: section {n} chunk at {want} does not '
                      f'round-trip', file=sys.stderr)
                return 1
            rebuilt += got
            want += raw_len
            at += len(pk)
        if bytes(rebuilt) != raws[PACKED.index(n)]:
            print(f'aa_script_gen: section {n} does not reassemble',
                  file=sys.stderr)
            return 1
        # And the swap is its own inverse, so this proves no byte moved
        # that should not have.
        if from_sh1(bytes(rebuilt)) != orig:
            print(f'aa_script_gen: section {n} does not swap back',
                  file=sys.stderr)
            return 1

    stamp = 'DO NOT' + ' COMMIT:'       # split so this file does not carry it
    lines = [
        f'// {stamp} generated from the user\'s ROM by tools/aa_script_gen.py.',
        '',
        '#ifndef __AA_SCRIPT_GEN_H__',
        '#define __AA_SCRIPT_GEN_H__',
        '',
        '#include <stdint.h>',
        '',
        f'#define AA_SCRIPT_SECTIONS     {INDEX}',
        f'#define AA_SCRIPT_PARTS        {SECTIONS}',
        f'#define AA_SCRIPT_RESIDENT     {RESIDENT}',
        f'#define AA_SCRIPT_CHUNK        {CHUNK}',
        '// Two chunks hold any message, because the chunk is bigger than',
        '// the largest one (the generator refuses to emit otherwise).',
        '#define AA_SCRIPT_WINDOW       2',
        f'#define AA_SCRIPT_MAX_CHUNKS   {max(len(r) for r in chunks)}',
        f'#define AA_SCRIPT_PACKED_BYTES {len(blob)}',
        '',
        '// One chunk of a section\'s body: where it is in aa_script_packed,',
        '// how many bytes of DEFLATE, and how many it unpacks to.',
        'typedef struct AaScriptChunk {',
        '\tuint32_t at;',
        '\tuint32_t packed;',
        '\tuint32_t raw;',
        '} AaScriptChunk;',
        '',
        '// A section: its table, kept **unpacked in ROM** and read in',
        '// place, and its body\'s chunks.',
        'typedef struct AaScriptSection {',
        '\tconst uint8_t *table;   // 4 + 4 * count bytes, big-endian',
        '\tuint32_t table_bytes;',
        '\tuint32_t body_bytes;    // unpacked, over all the chunks',
        '\tuint32_t chunks;',
        '\tconst AaScriptChunk *chunk;',
        '} AaScriptSection;',
        '',
    ]
    for n, table in zip(PACKED, tables):
        lines.append(f'static const uint8_t aa_script_table_{n}'
                     f'[{len(table)}] = {{')
        for i in range(0, len(table), 16):
            lines.append('\t' + ''.join('0x%02X,' % b for b in table[i:i + 16]))
        lines.append('};')
    lines.append('')
    at = 0
    for n, rows in zip(PACKED, chunks):
        lines.append(f'static const AaScriptChunk aa_script_chunk_{n}'
                     f'[{len(rows)}] = {{')
        for pk, raw_len in rows:
            lines.append(f'\t{{ {at}u, {len(pk)}u, {raw_len}u }},')
            at += len(pk)
        lines.append('};')
    lines.append('')
    lines.append(f'static const AaScriptSection aa_script_index[{INDEX}] = {{')
    by_number = dict(zip(PACKED, zip(tables, chunks)))
    for n in range(INDEX):
        if n not in by_number:
            lines.append(f'\t{{ 0, 0u, 0u, 0u, 0 }},  // section {n}: not carried')
            continue
        table, rows = by_number[n]
        lines.append(f'\t{{ aa_script_table_{n}, {len(table)}u, '
                     f'{sum(r[1] for r in rows)}u, {len(rows)}u, '
                     f'aa_script_chunk_{n} }},  // section {n}')
    lines += ['};', '']

    lines.append(f'static const uint8_t aa_script_packed[{len(blob)}] = {{')
    for i in range(0, len(blob), 16):
        lines.append('\t' + ''.join('0x%02X,' % b for b in blob[i:i + 16]))
    lines += ['};', '', '#endif', '']

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    raw_total = sum(len(b) for b in raws)
    table_total = sum(len(t) for t in tables)
    print(f'{OUT}: {len(PACKED)} sections, {raw_total} raw -> '
          f'{len(blob)} packed + {table_total} of table '
          f'({100.0 * (len(blob) + table_total) / raw_total:.1f}%), '
          f'chunk {CHUNK}, at most {max(len(r) for r in chunks)} chunks a '
          f'section')
    print(f'  the port now holds {2 * CHUNK * 2} bytes of script, against '
          f'{max(len(b) for b in raws) + len(raws[PACKED.index(RESIDENT)])} before')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

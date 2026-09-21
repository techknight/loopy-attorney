#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write host/inflate_vectors.h: test streams for src/aa_inflate.c.

    python3 tools/mk_inflate_vectors.py

Every stream is raw DEFLATE made by Python's zlib from synthetic data (a
fixed pseudo-random generator; nothing from the game), chosen to reach each
kind of block.  A vector is the packed bytes with the length and the FNV-1a
hash of what they unpack to, so the header stays small however big the
output is.  The header is committed; rerunning this script reproduces it
byte for byte.  The maximum-distance case is not here: the harness
assembles that stream itself.
"""
import os
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(os.path.dirname(HERE), 'host', 'inflate_vectors.h')


def noise(n, seed):
    out = bytearray()
    x = seed
    for _ in range(n):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        out.append(x & 0xFF)
    return bytes(out)


def fnv1a(data):
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def deflate(data, level=9, strategy=zlib.Z_DEFAULT_STRATEGY):
    c = zlib.compressobj(level, zlib.DEFLATED, -15, 9, strategy)
    return c.compress(data) + c.flush()


def structured(n, seed):
    """Short phrases drawn from a small set, with noise mixed in: gives a
    dynamic block real literal, length and distance alphabets."""
    rnd = noise(n, seed)
    words = [noise(3 + (k % 9), 100 + k) for k in range(40)]
    out = bytearray()
    i = 0
    while len(out) < n:
        out += words[rnd[i] % len(words)]
        if rnd[i + 1] < 40:
            out += rnd[i + 2:i + 2 + rnd[i + 1] % 7]
        i = (i + 3) % (n - 16)
    return bytes(out[:n])


def vectors():
    yield 'empty', b'', deflate(b'')
    raw = noise(300, 2463534242)
    yield 'stored', raw, deflate(raw, level=0)
    raw = structured(1200, 12345)
    yield 'fixed', raw, deflate(raw, strategy=zlib.Z_FIXED)
    raw = structured(9000, 777)
    yield 'dynamic', raw, deflate(raw)
    raw = b'\x07' * 70000
    yield 'run', raw, deflate(raw)
    raw = structured(3000, 99) + noise(500, 5) + structured(3000, 99)
    yield 'mixed', raw, deflate(raw, level=6)


def main():
    lines = [
        '// Loopy Attorney',
        '// Copyright (C) 2026 Derek Quenneville',
        '// SPDX-License-Identifier: GPL-2.0-or-later',
        '//',
        '// Test streams for src/aa_inflate.c. Written by',
        '// tools/mk_inflate_vectors.py from synthetic data; do not edit.',
        '//',
        '',
        '#ifndef __INFLATE_VECTORS_H__',
        '#define __INFLATE_VECTORS_H__',
        '',
        '#include <stdint.h>',
        '',
    ]
    table = []
    for name, raw, packed in vectors():
        assert zlib.decompress(packed, -15) == raw
        body = ', '.join(f'0x{b:02x}' for b in packed) or '0'
        wrapped = []
        row = ''
        for tok in body.split(', '):
            if len(row) + len(tok) + 2 > 74:
                wrapped.append(row.rstrip())
                row = ''
            row += tok + ', '
        wrapped.append(row.rstrip().rstrip(','))
        lines.append(f'static const uint8_t vec_{name}[] = {{')
        lines += ['\t' + w for w in wrapped]
        lines.append('};')
        lines.append('')
        table.append(f'\t{{ "{name}", vec_{name}, {len(packed)}u, '
                     f'{len(raw)}u, 0x{fnv1a(raw):08x}u }},')
    lines += [
        'static const struct {',
        '\tconst char *name;',
        '\tconst uint8_t *packed;',
        '\tunsigned packed_len;',
        '\tunsigned raw_len;',
        '\tuint32_t raw_fnv1a;',
        '} inflate_vectors[] = {',
    ] + table + ['};', '', '#endif', '']
    with open(OUT, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lines))
    print(f'{OUT}: {os.path.getsize(OUT)} bytes')


if __name__ == '__main__':
    main()

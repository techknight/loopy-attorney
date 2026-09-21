#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""LZSS for the cartridge's asset store.

The Loopy's cartridge window is 4 MB and the game's art is many times
that, so everything is stored compressed and unpacked into work RAM as it
is needed.  This is the baseline format, the one every other candidate is
measured against: the plain byte-oriented LZSS that decodes in a few dozen
SH-1 instructions (platform/lp_lz.c):

    flag byte: 8 tokens, MSB first; 1 = literal byte, 0 = match
    match:     two bytes  dddddddd dddd llll
               distance = d + 1 (1..4096 back), length = l + 3 (3..18)

Matches may overlap their own output (a run is distance 1).  The raw
length is carried by the caller, not the stream.

    python3 tools/aa_lz.py --selftest        # round trips; needs no ROM
    python3 tools/aa_lz.py --census [N]      # ratios over the ROM's art: every
                                             # Nth entry of each /data.bin
                                             # archive (default 25), decoded
                                             # first, then packed with this
    python3 tools/aa_lz.py IN OUT            # compress a file
"""
import os
import sys

WINDOW = 4096
MIN_MATCH = 3
MAX_MATCH = 18


def compress(data):
    """Greedy LZSS with a hash chain over 3-byte prefixes."""
    n = len(data)
    out = bytearray()
    head = {}            # 3-byte prefix -> list of positions (newest last)
    i = 0
    flags = 0
    nflags = 0
    flag_pos = -1
    tokens = bytearray()

    def flush():
        nonlocal flags, nflags, flag_pos, tokens
        if nflags:
            out.append(flags << (8 - nflags))
            out.extend(tokens)
        flags = 0
        nflags = 0
        tokens = bytearray()

    while i < n:
        best_len, best_dist = 0, 0
        if i + MIN_MATCH <= n:
            key = data[i:i + MIN_MATCH]
            cands = head.get(key)
            if cands:
                lo = i - WINDOW
                # newest first, bounded so a run of identical bytes stays fast
                for p in reversed(cands[-64:]):
                    if p < lo:
                        break
                    l = MIN_MATCH
                    mx = min(MAX_MATCH, n - i)
                    while l < mx and data[p + l] == data[i + l]:
                        l += 1
                    if l > best_len:
                        best_len, best_dist = l, i - p
                        if l == mx:
                            break
        if best_len >= MIN_MATCH:
            d = best_dist - 1
            l = best_len - MIN_MATCH
            tokens.append(d >> 4)
            tokens.append(((d & 15) << 4) | l)
            flags = (flags << 1) | 0
            step = best_len
        else:
            tokens.append(data[i])
            flags = (flags << 1) | 1
            step = 1
        nflags += 1
        if nflags == 8:
            out.append(flags)
            out.extend(tokens)
            flags, nflags, tokens = 0, 0, bytearray()
        # index every position we step over
        for k in range(i, i + step):
            if k + MIN_MATCH <= n:
                key = data[k:k + MIN_MATCH]
                lst = head.get(key)
                if lst is None:
                    head[key] = [k]
                else:
                    lst.append(k)
                    if len(lst) > 256:
                        del lst[:128]
        i += step
    flush()
    return bytes(out)


def decompress(src, raw_len):
    """Reference decoder: the same algorithm as platform/lp_lz.c."""
    out = bytearray()
    i = 0
    flags = 0
    nbits = 0
    while len(out) < raw_len:
        if nbits == 0:
            flags = src[i]
            i += 1
            nbits = 8
        if flags & 0x80:
            out.append(src[i])
            i += 1
        else:
            b0, b1 = src[i], src[i + 1]
            i += 2
            dist = ((b0 << 4) | (b1 >> 4)) + 1
            ln = (b1 & 15) + 3
            for _ in range(ln):
                out.append(out[-dist])
        flags = (flags << 1) & 0xFF
        nbits -= 1
    return bytes(out)


def selftest():
    noise = bytearray()
    x = 2463534242
    for _ in range(5000):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        noise.append(x & 0xFF)
    samples = [
        ('empty', b''),
        ('one byte', b'Q'),
        ('noise (literals only)', bytes(noise)),
        ('one long run (distance 1)', b'\x07' * 50000),
        ('short period', b'xyz' * 700),
        ('far match (distance 4096)', bytes(noise[:4096]) + bytes(noise[:40])),
        ('past the window (distance 4097)', bytes(noise[:4097]) + bytes(noise[:40])),
        ('match lengths 3..40', b''.join(
            bytes(noise[:n]) + bytes([n]) for n in range(3, 41))),
        ('seven tokens (a partial flag byte)', bytes(noise[:7])),
    ]
    ok = True
    for name, d in samples:
        if decompress(compress(d), len(d)) != d:
            print(f'{name}: ROUND TRIP FAILED')
            ok = False
    print('aa_lz selftest:', 'ok' if ok else 'FAILED')
    return ok


def census(step):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from aa_rom import Rom
    from aa_arc import Chain
    chain = Chain(Rom.open().file('/data.bin'))
    print(f'every {step}th entry of each archive: decoded size, the ROM\'s own '
          f'packing, this LZSS')
    ok = True
    for n, sub in enumerate(chain.subs):
        raw = theirs = ours = count = 0
        for i in range(0, len(sub), step):
            d = sub.decoded(i)
            c = compress(d)
            if decompress(c, len(d)) != d:
                print(f'sub {n} entry {i}: ROUND TRIP FAILED')
                ok = False
            raw += len(d)
            theirs += len(sub.entry(i))
            ours += len(c)
            count += 1
        print(f'sub {n}: {count:4d} entries  {raw:9d} raw  '
              f'{theirs:8d} ({100.0 * theirs / raw:5.1f}%) ROM  '
              f'{ours:8d} ({100.0 * ours / raw:5.1f}%) LZSS')
    return ok


if __name__ == '__main__':
    if len(sys.argv) == 2 and sys.argv[1] == '--selftest':
        sys.exit(0 if selftest() else 1)
    if len(sys.argv) in (2, 3) and sys.argv[1] == '--census':
        sys.exit(0 if census(int(sys.argv[2]) if len(sys.argv) == 3 else 25) else 1)
    if len(sys.argv) == 3:
        with open(sys.argv[1], 'rb') as fh:
            d = fh.read()
        c = compress(d)
        assert decompress(c, len(d)) == d
        with open(sys.argv[2], 'wb') as fh:
            fh.write(c)
        print(f'{len(d)} -> {len(c)}')
        sys.exit(0)
    sys.exit(__doc__)

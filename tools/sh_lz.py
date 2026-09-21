#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""LZSS for the cartridge's asset store.

The Loopy's cartridge is capped at 4 MB by the linker script and the
disc's art is 4 MB raw, so backgrounds and sheets are stored compressed
and unpacked into work RAM when a scene loads.  The format is the plain
byte-oriented LZSS that decodes in a few dozen SH-1 instructions
(platform/lp_lz.c):

    flag byte: 8 tokens, MSB first; 1 = literal byte, 0 = match
    match:     two bytes  dddddddd dddd llll
               distance = d + 1 (1..4096 back), length = l + 3 (3..18)

Matches may overlap their own output (a run is distance 1).  The raw
length is carried by the caller, not the stream.

    python3 tools/sh_lz.py --selftest        # round-trip every CG file, print ratios
    python3 tools/sh_lz.py IN OUT            # compress a file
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
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from saturn_disc import Disc
    disc = Disc.open()
    total_raw = total_packed = 0
    ok = True
    for name, lba, size in disc.files():
        if not name.startswith('CG_'):
            continue
        d = disc.file(name)
        c = compress(d)
        if decompress(c, len(d)) != d:
            print(f'{name}: ROUND TRIP FAILED')
            ok = False
        total_raw += len(d)
        total_packed += len(c)
        print(f'{name:14} {len(d):8d} -> {len(c):8d}  {100.0 * len(c) / len(d):5.1f}%')
    print(f'{"total":14} {total_raw:8d} -> {total_packed:8d}  '
          f'{100.0 * total_packed / total_raw:5.1f}%')
    print('sh_lz selftest:', 'ok' if ok else 'FAILED')
    return ok


if __name__ == '__main__':
    if len(sys.argv) == 2 and sys.argv[1] == '--selftest':
        sys.exit(0 if selftest() else 1)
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

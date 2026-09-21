#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The DS BIOS compression formats the game's archives use.

Every compressed block opens with a 4-byte header: a type byte, then the
decompressed size in 24 bits, little-endian.

    0x10  LZ10   flag bytes, MSB first; a set bit is a 2-byte match:
                 length 3..18 in the top nibble, distance 1..4096 in the
                 other twelve bits
    0x11  LZ11   the same with three match encodings, for lengths to 65808
    0x30  RLE    a flag byte per packet: bit 7 set is a run (3..130 of the
                 byte that follows), clear is 1..128 literal bytes

    from aa_codec import decode
    raw = decode(block)              # by the block's own type byte

    python3 tools/aa_codec.py --selftest

Huffman (0x2x) blocks have not been seen in this game and are refused by
name rather than half-supported; the census reports any it meets.

The encoders exist for the self-test (every decoder is checked against an
encoder written from the same description, over data chosen to reach each
branch) and make no attempt at a good ratio. The cartridge's own packing is
a different format (tools/aa_lz.py).
"""
import os
import sys

LZ10, LZ11, RLE = 0x10, 0x11, 0x30
NAMES = {LZ10: 'LZ10', LZ11: 'LZ11', RLE: 'RLE'}


class CodecError(Exception):
    """A malformed or unsupported block; the message says exactly what."""


def header(block):
    """-> (type byte, decompressed size)."""
    if len(block) < 4:
        raise CodecError(f'block of {len(block)} bytes has no header')
    return block[0], block[1] | (block[2] << 8) | (block[3] << 16)


def _copy(out, dist, length, size):
    if dist > len(out):
        raise CodecError(f'match reaches {dist} back with only '
                         f'{len(out)} bytes written')
    length = min(length, size - len(out))
    if dist >= length:
        # The source does not overlap what is being written: one slice.
        start = len(out) - dist
        out += out[start:start + length]
        return
    for _ in range(length):
        out.append(out[-dist])


def _lz(block, eleven):
    _, size = header(block)
    out = bytearray()
    p = 4
    try:
        while len(out) < size:
            flags = block[p]
            p += 1
            for bit in range(7, -1, -1):
                if len(out) >= size:
                    break
                if not (flags >> bit) & 1:
                    out.append(block[p])
                    p += 1
                    continue
                b0 = block[p]
                if not eleven:
                    length = (b0 >> 4) + 3
                    dist = (((b0 & 0xF) << 8) | block[p + 1]) + 1
                    p += 2
                elif b0 >> 4 == 0:
                    length = (((b0 & 0xF) << 4) | (block[p + 1] >> 4)) + 0x11
                    dist = (((block[p + 1] & 0xF) << 8) | block[p + 2]) + 1
                    p += 3
                elif b0 >> 4 == 1:
                    length = (((b0 & 0xF) << 12) | (block[p + 1] << 4)
                              | (block[p + 2] >> 4)) + 0x111
                    dist = (((block[p + 2] & 0xF) << 8) | block[p + 3]) + 1
                    p += 4
                else:
                    length = (b0 >> 4) + 1
                    dist = (((b0 & 0xF) << 8) | block[p + 1]) + 1
                    p += 2
                _copy(out, dist, length, size)
    except IndexError:
        raise CodecError(f'block ends after {len(out)} of {size} bytes')
    return bytes(out), p


def _rle(block):
    _, size = header(block)
    out = bytearray()
    p = 4
    try:
        while len(out) < size:
            flag = block[p]
            p += 1
            if flag & 0x80:
                out += bytes([block[p]]) * ((flag & 0x7F) + 3)
                p += 1
            else:
                n = (flag & 0x7F) + 1
                if p + n > len(block):
                    raise IndexError
                out += block[p:p + n]
                p += n
    except IndexError:
        raise CodecError(f'block ends after {len(out)} of {size} bytes')
    if len(out) != size:
        raise CodecError(f'RLE wrote {len(out)} bytes, header says {size}')
    return bytes(out), p


def decode_used(block):
    """-> (decompressed bytes, packed bytes consumed): for data that holds
    blocks back to back with no table of their lengths."""
    kind, _ = header(block)
    if kind == LZ10:
        return _lz(block, False)
    if kind == LZ11:
        return _lz(block, True)
    if kind == RLE:
        return _rle(block)
    if kind & 0xF0 == 0x20:
        raise CodecError(f'Huffman block (type {kind:#04x}): not supported; '
                         f'none was expected in this game')
    raise CodecError(f'unknown block type {kind:#04x}')


def decode(block):
    return decode_used(block)[0]


def decode_as_game(block):
    """What the game's own unpacker (sub_020076B8) makes of a block: it is
    an LZ10 decoder that takes the size from the header and never looks at
    the type byte.  /mes_all.bin relies on that: half its entries open with
    0x33, not 0x10, and are LZ10 all the same."""
    return _lz(block, False)[0]


# -- encoders, for the self-test ---------------------------------------------

def _head(kind, size):
    if size >= 1 << 24:
        raise CodecError('too big for a 24-bit size')
    return bytes([kind, size & 0xFF, (size >> 8) & 0xFF, size >> 16])


def _longest(data, pos, max_len, max_dist=4096):
    best_len, best_dist = 0, 0
    start = max(0, pos - max_dist)
    limit = min(max_len, len(data) - pos)
    for cand in range(pos - 1, start - 1, -1):
        n = 0
        while n < limit and data[cand + n] == data[pos + n]:
            n += 1
        if n > best_len:
            best_len, best_dist = n, pos - cand
            if n == limit:
                break
    return best_len, best_dist


def encode_lz(data, eleven=False):
    out = bytearray(_head(LZ11 if eleven else LZ10, len(data)))
    max_len = 0x10110 if eleven else 18
    pos = 0
    while pos < len(data):
        flag_at = len(out)
        out.append(0)
        for bit in range(7, -1, -1):
            if pos >= len(data):
                break
            length, dist = _longest(data, pos, max_len)
            if length < 3:
                out.append(data[pos])
                pos += 1
                continue
            out[flag_at] |= 1 << bit
            d = dist - 1
            if not eleven:
                out += bytes([((length - 3) << 4) | (d >> 8), d & 0xFF])
            elif length <= 0x10:
                out += bytes([((length - 1) << 4) | (d >> 8), d & 0xFF])
            elif length <= 0x110:
                n = length - 0x11
                out += bytes([n >> 4, ((n & 0xF) << 4) | (d >> 8), d & 0xFF])
            else:
                n = length - 0x111
                out += bytes([0x10 | (n >> 12), (n >> 4) & 0xFF,
                              ((n & 0xF) << 4) | (d >> 8), d & 0xFF])
            pos += length
    return bytes(out)


def encode_rle(data):
    out = bytearray(_head(RLE, len(data)))
    pos = 0
    lit = bytearray()

    def flush():
        while lit:
            chunk = lit[:128]
            out.append(len(chunk) - 1)
            out.extend(chunk)
            del lit[:128]

    while pos < len(data):
        run = 1
        while pos + run < len(data) and run < 130 and data[pos + run] == data[pos]:
            run += 1
        if run >= 3:
            flush()
            out += bytes([0x80 | (run - 3), data[pos]])
            pos += run
        else:
            lit.append(data[pos])
            pos += 1
    flush()
    return bytes(out)


# -- self-test -----------------------------------------------------------------

def _samples():
    rnd = bytearray()
    x = 12345
    for _ in range(3000):
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        rnd.append((x >> 16) & 0xFF)
    yield 'empty', b''
    yield 'one byte', b'A'
    yield 'two bytes', b'AB'
    yield 'noise (literals only)', bytes(rnd)
    yield 'one long run', b'\x00' * 70000
    yield 'runs of every length 1..140', b''.join(
        bytes([n & 0xFF]) * n + b'\xFE\xFD' for n in range(1, 141))
    yield 'short period (overlapping matches)', b'abc' * 500
    yield 'far match (distance 4096)', bytes(rnd[:4096]) + bytes(rnd[:64])
    yield 'match lengths 3..300', b''.join(
        bytes(rnd[:n]) + bytes([0xA0 + (n & 0x3F)]) for n in range(3, 301))
    yield '129 literals then a run', bytes(rnd[:129]) + b'\x55' * 9


def selftest():
    ok = True
    for name, data in _samples():
        for label, enc in (('LZ10', lambda d: encode_lz(d, False)),
                           ('LZ11', lambda d: encode_lz(d, True)),
                           ('RLE', encode_rle)):
            packed = enc(data)
            try:
                good = decode(packed) == data
            except CodecError as e:
                good = False
                print(f'  {label} {name}: {e}')
            if not good:
                ok = False
                print(f'FAIL {label}: {name}')
    # The refusals.
    for bad, what in ((b'\x28\x04\x00\x00\x00', 'Huffman'),
                      (b'\x77\x04\x00\x00\x00', 'unknown type'),
                      (b'\x10\x10\x00\x00\x00\x41', 'truncated LZ10'),
                      (b'\x10\x08\x00\x00\x80\x00\x05', 'match before start'),
                      (b'\x30', 'no header')):
        try:
            decode(bad)
            ok = False
            print(f'FAIL: {what} was not refused')
        except CodecError:
            pass
    print('aa_codec selftest:', 'ok' if ok else 'FAILED')
    return ok


def main(argv):
    if argv == ['--selftest']:
        return 0 if selftest() else 1
    print('usage: aa_codec.py --selftest', file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

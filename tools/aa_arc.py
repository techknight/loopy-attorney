#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The game's nameless archives: /data.bin and /mes_all.bin.

An archive is a count, then that many (offset, size) pairs, then the
entries; offsets are from the archive's own start, and the first entry
begins exactly where the table ends.  /mes_all.bin is one archive.
/data.bin is a chain of them, each starting at the 4-byte-aligned end of
the one before, followed by a tail that is not an archive (its directory
is in the program; see the archive notes).

Nothing here is a copy of the game's tables: the chain is found by that
structural rule each time, from the user's own ROM.

    from aa_arc import Chain
    chain = Chain(rom.file('/data.bin'))
    chain.subs[2].entry(17)          # the packed bytes
    chain.subs[2].decoded(17)        # through aa_codec
    chain.tail                       # (offset, size) of what follows

    python3 tools/aa_arc.py --info   [/data.bin | /mes_all.bin]
    python3 tools/aa_arc.py --check  [/data.bin | /mes_all.bin]
    python3 tools/aa_arc.py --tail
    python3 tools/aa_arc.py --scan

--info reads headers only.  --check decodes every entry and compares the
result's length with the entry's own header.
--tail walks /data.bin's tail as compressed blocks laid back to back (each
padded to a 4-byte boundary) and reports how far that reading holds.  It
is a measuring aid: which block is what comes from the program's own
directory, not from this walk.
--scan maps the tail instead: every archive embedded in it (the program
reaches them through constant offsets; the format's own rule finds them
without those) and the gaps between, which hold palettes, arrays of raw
records and single blocks.
"""
import collections
import struct
import sys

import aa_codec
from aa_rom import Rom, RomError


class ArcError(Exception):
    """A malformed archive; the message says exactly what."""


class Archive:
    """One count-prefixed archive at `base` within `data`."""

    def __init__(self, data, base):
        self.data = data
        self.base = base
        count = struct.unpack_from('<I', data, base)[0]
        table_end = 4 + 8 * count
        if count == 0 or base + table_end > len(data):
            raise ArcError(f'no archive at {base:#x}: count {count}')
        pairs = struct.unpack_from(f'<{2 * count}I', data, base + 4)
        self.entries = list(zip(pairs[0::2], pairs[1::2]))
        if self.entries[0][0] != table_end:
            raise ArcError(f'no archive at {base:#x}: the first entry is at '
                           f'{self.entries[0][0]:#x}, the table ends at '
                           f'{table_end:#x}')
        end = table_end
        for i, (off, size) in enumerate(self.entries):
            if off < end or base + off + size > len(data):
                raise ArcError(f'archive at {base:#x}: entry {i} '
                               f'({off:#x}+{size:#x}) overlaps or overruns')
            end = off + size
        self.size = end

    def __len__(self):
        return len(self.entries)

    def entry(self, i):
        off, size = self.entries[i]
        return self.data[self.base + off:self.base + off + size]

    def decoded(self, i):
        return aa_codec.decode(self.entry(i))


class Chain:
    """Archives end to end, then whatever is left."""

    def __init__(self, data):
        self.data = data
        self.subs = []
        base = 0
        while base < len(data):
            try:
                sub = Archive(data, base)
            except ArcError:
                break
            self.subs.append(sub)
            base = (base + sub.size + 3) & ~3
        if not self.subs:
            raise ArcError('no archive at the start of the file')
        self.tail = (base, len(data) - base)


def info(chain):
    lines = []
    for n, sub in enumerate(chain.subs):
        kinds = collections.Counter()
        sizes = collections.Counter()
        packed = raw = 0
        for i in range(len(sub)):
            block = sub.entry(i)
            packed += len(block)
            if len(block) >= 4:
                kind, size = aa_codec.header(block)
                if kind in aa_codec.NAMES:
                    kinds[aa_codec.NAMES[kind]] += 1
                    sizes[size] += 1
                    raw += size
                    continue
            kinds[f'first byte {block[0]:#04x}' if block else 'empty'] += 1
            raw += len(block)
        top = ', '.join(f'{s} x{c}' for s, c in sizes.most_common(4))
        more = f' (+{len(sizes) - 4} more sizes)' if len(sizes) > 4 else ''
        lines.append(
            f'sub {n}: at {sub.base:#010x}, {len(sub):5d} entries, '
            f'packed {packed:9d}, decoded {raw:9d}\n'
            f'        kinds: {dict(kinds)}\n'
            f'        decoded sizes: {top}{more}')
    off, size = chain.tail
    head = chain.data[off:off + 8].hex(' ')
    lines.append(f'tail:  at {off:#010x}, {size} bytes, begins {head}')
    return '\n'.join(lines)


def check(chain):
    bad = 0
    total = 0
    for n, sub in enumerate(chain.subs):
        for i in range(len(sub)):
            block = sub.entry(i)
            if len(block) < 4 or block[0] not in aa_codec.NAMES:
                continue        # not a compressed block; --info counts them
            total += 1
            try:
                _, size = aa_codec.header(block)
                got = len(aa_codec.decode(block))
                if got != size:
                    raise aa_codec.CodecError(f'decoded {got}, header {size}')
            except aa_codec.CodecError as e:
                bad += 1
                print(f'sub {n} entry {i}: {e}')
    print(f'aa_arc check: {total - bad} of {total} compressed entries decode '
          f'to their stated length')
    return bad == 0


def walk_tail(chain):
    """-> ([(offset, packed, decoded, kind)], offset where the walk stopped,
    why).  Offsets are within the file."""
    data = chain.data
    p, size = chain.tail
    end = p + size
    blocks = []
    why = 'end of file'
    while p < end:
        try:
            raw, used = aa_codec.decode_used(data[p:])
        except aa_codec.CodecError as e:
            why = str(e)
            break
        blocks.append((p, used, len(raw), data[p]))
        p = (p + used + 3) & ~3
    return blocks, min(p, end), why


def tail_report(chain):
    blocks, stop, why = walk_tail(chain)
    off, size = chain.tail
    sizes = collections.Counter(b[2] for b in blocks)
    kinds = collections.Counter(aa_codec.NAMES[b[3]] for b in blocks)
    lines = [
        f'tail at {off:#010x}, {size} bytes',
        f'  {len(blocks)} blocks walked, packed '
        f'{sum(b[1] for b in blocks)}, decoded {sum(b[2] for b in blocks)}',
        f'  kinds: {dict(kinds)}',
        '  decoded sizes: ' + ', '.join(
            f'{s} x{c}' for s, c in sizes.most_common(12))
        + (f' (+{len(sizes) - 12} more)' if len(sizes) > 12 else ''),
        f'  stopped at {stop:#010x} ({off + size - stop} bytes short of the '
        f'end): {why}',
    ]
    return '\n'.join(lines)


def scan(chain, min_entries=2):
    """Every archive embedded in the tail, found by the format's own rule
    (the first entry begins exactly where the table ends, entries ascend and
    stay in bounds), and what lies between them.
    -> [('archive', offset, Archive) | ('gap', offset, length)]

    An archive of one entry satisfies the rule too easily to be believed on
    structure alone, so those are left inside the gaps unless min_entries
    says otherwise."""
    data = chain.data
    p, size = chain.tail
    end = p + size
    out = []
    gap_from = p
    while p + 12 <= end:
        count, first = struct.unpack_from('<2I', data, p)
        if min_entries <= count <= 100000 and first == 4 + 8 * count:
            try:
                arc = Archive(data, p)
            except ArcError:
                arc = None
            if arc is not None:
                if p > gap_from:
                    out.append(('gap', gap_from, p - gap_from))
                out.append(('archive', p, arc))
                p = (p + arc.size + 3) & ~3
                gap_from = p
                continue
        p += 4
    if end > gap_from:
        out.append(('gap', gap_from, end - gap_from))
    return out


def scan_report(chain):
    lines = []
    n_arc = n_entries = arc_bytes = gap_bytes = 0
    for item in scan(chain):
        if item[0] == 'gap':
            _, off, length = item
            gap_bytes += length
            head = chain.data[off:off + 8].hex(' ')
            lines.append(f'  gap      {off:#010x}  {length:9d} bytes  begins {head}')
            continue
        _, off, arc = item
        kinds = collections.Counter()
        sizes = collections.Counter()
        for i in range(len(arc)):
            block = arc.entry(i)
            kind, size = aa_codec.header(block) if len(block) >= 4 else (None, 0)
            if kind in aa_codec.NAMES:
                kinds[aa_codec.NAMES[kind]] += 1
                sizes[size] += 1
            else:
                kinds['raw'] += 1
                sizes[len(block)] += 1
        top = ', '.join(f'{s} x{c}' for s, c in sizes.most_common(3))
        more = f' (+{len(sizes) - 3} sizes)' if len(sizes) > 3 else ''
        kind_s = ' '.join(f'{k}:{c}' for k, c in kinds.items())
        lines.append(f'  archive  {off:#010x}  {arc.size:9d} bytes  '
                     f'{len(arc):5d} entries  {kind_s}  [{top}{more}]')
        n_arc += 1
        n_entries += len(arc)
        arc_bytes += arc.size
    off, size = chain.tail
    head = [f'tail at {off:#010x}, {size} bytes: {n_arc} archives holding '
            f'{n_entries} entries in {arc_bytes} bytes; {gap_bytes} bytes '
            f'between them']
    return '\n'.join(head + lines)


def main(argv):
    if argv and argv[0] == '--scan':
        try:
            chain = Chain(Rom.open().file('/data.bin'))
        except (RomError, ArcError) as e:
            print(f'aa_arc: {e}', file=sys.stderr)
            return 1
        print(scan_report(chain))
        return 0
    if not argv or argv[0] not in ('--info', '--check', '--tail'):
        print('usage: aa_arc.py --info|--check|--tail [/data.bin | /mes_all.bin]',
              file=sys.stderr)
        return 2
    path = argv[1] if len(argv) > 1 else '/data.bin'
    try:
        chain = Chain(Rom.open().file(path))
    except (RomError, ArcError) as e:
        print(f'aa_arc: {e}', file=sys.stderr)
        return 1
    if argv[0] == '--tail':
        print(tail_report(chain))
        return 0
    if argv[0] == '--info':
        print(path)
        print(info(chain))
        return 0
    return 0 if check(chain) else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The game's sound archive, /sound_data.sdat: a standard Nitro SDAT.

    from aa_sdat import Sdat
    sdat = Sdat(rom.file('/sound_data.sdat'))
    sdat.seq[5]                 # -> Seq(number, name, file, bank, ...) or None
    sdat.file(sdat.seq[5].file) # the SSEQ's bytes

    python3 tools/aa_sdat.py --info
    python3 tools/aa_sdat.py --list [seq|bank|wavearc|player]

The game starts music and effects by sequence number (the script's track
and effect IDs are these numbers: sub_02025874, sub_020258F4), so the list
is the key to which sequences a set of scripts needs.

Layout.  A header names four blocks.  SYMB holds the names, INFO the
records, FAT the files' offsets and sizes, FILE the files.  SYMB and INFO
each open with eight offsets, one per kind of record -- sequences, sequence
archives, banks, wave archives, players, groups, stream players, streams --
to a count followed by that many offsets (0 = no such entry); all offsets
are from the block's own start.  A sequence's record is: file ID, an
unknown word, bank, volume, channel priority, player priority, player.
"""
import collections
import struct
import sys

from aa_rom import Rom, RomError

KINDS = ('seq', 'seqarc', 'bank', 'wavearc', 'player', 'group', 'player2',
         'strm')

Seq = collections.namedtuple('Seq', 'number name file bank volume cpr ppr player')
Bank = collections.namedtuple('Bank', 'number name file wavearcs')
WaveArc = collections.namedtuple('WaveArc', 'number name file')


class SdatError(Exception):
    """A malformed sound archive; the message says exactly what."""


class Sdat:
    def __init__(self, data):
        self.data = data
        if data[:4] != b'SDAT':
            raise SdatError('not an SDAT (no "SDAT" at the start)')
        (self.symb_off, self.symb_size, self.info_off, self.info_size,
         self.fat_off, self.fat_size, self.file_off,
         self.file_size) = struct.unpack_from('<8I', data, 0x10)
        for off, tag in ((self.symb_off, b'SYMB'), (self.info_off, b'INFO'),
                         (self.fat_off, b'FAT ')):
            if off and data[off:off + 4] != tag:
                raise SdatError(f'no {tag.decode().strip()} block at {off:#x}')
        count = struct.unpack_from('<I', data, self.fat_off + 8)[0]
        self.fat = [struct.unpack_from('<2I', data, self.fat_off + 12 + 16 * i)
                    for i in range(count)]
        self.names = {k: self._names(i) for i, k in enumerate(KINDS)}
        self.counts = {k: len(self._records(i)) for i, k in enumerate(KINDS)}
        self.seq = self._seqs()
        self.bank = self._banks()
        self.wavearc = self._wavearcs()

    def _table(self, block, index):
        off = struct.unpack_from('<I', self.data, block + 8 + 4 * index)[0]
        if not off:
            return []
        count = struct.unpack_from('<I', self.data, block + off)[0]
        return list(struct.unpack_from(f'<{count}I', self.data,
                                       block + off + 4))

    def _records(self, index):
        return self._table(self.info_off, index)

    def _names(self, index):
        if not self.symb_off or index == 1:     # SEQARC names nest; unused
            return {}
        out = {}
        for n, off in enumerate(self._table(self.symb_off, index)):
            if off:
                at = self.symb_off + off
                end = self.data.index(b'\0', at)
                out[n] = self.data[at:end].decode('ascii', 'replace')
        return out

    def _seqs(self):
        out = []
        for n, off in enumerate(self._records(0)):
            if not off:
                out.append(None)
                continue
            f, _u, bank, vol, cpr, ppr, player = struct.unpack_from(
                '<3H4B', self.data, self.info_off + off)
            out.append(Seq(n, self.names['seq'].get(n, ''), f, bank, vol,
                           cpr, ppr, player))
        return out

    def _banks(self):
        out = []
        for n, off in enumerate(self._records(2)):
            if not off:
                out.append(None)
                continue
            f, _u, *wa = struct.unpack_from('<6H', self.data,
                                            self.info_off + off)
            out.append(Bank(n, self.names['bank'].get(n, ''), f,
                            [w for w in wa if w != 0xFFFF]))
        return out

    def _wavearcs(self):
        out = []
        for n, off in enumerate(self._records(3)):
            if not off:
                out.append(None)
                continue
            f = struct.unpack_from('<I', self.data, self.info_off + off)[0]
            out.append(WaveArc(n, self.names['wavearc'].get(n, ''),
                               f & 0xFFFFFF))
        return out

    def file_size_of(self, file_id):
        return self.fat[file_id][1]

    def file(self, file_id):
        off, size = self.fat[file_id]
        return self.data[off:off + size]


def info(sdat):
    lines = [f'{len(sdat.data)} bytes; {len(sdat.fat)} files']
    for k in KINDS:
        if sdat.counts[k]:
            lines.append(f'  {k:8s} {sdat.counts[k]:4d}')
    seqs = [s for s in sdat.seq if s]
    lines.append(f'  sequences present: {len(seqs)} of {len(sdat.seq)} numbers; '
                 f'{sum(sdat.file_size_of(s.file) for s in seqs)} bytes of '
                 f'sequence data')
    return '\n'.join(lines)


def listing(sdat, kind):
    lines = []
    if kind == 'seq':
        for s in sdat.seq:
            if s:
                lines.append(f'{s.number:4d} {s.number:#05x}  {s.name:24s} '
                             f'file {s.file:4d} {sdat.file_size_of(s.file):7d} B  '
                             f'bank {s.bank:3d}  vol {s.volume:3d}  '
                             f'player {s.player}')
    elif kind == 'bank':
        for b in sdat.bank:
            if b:
                lines.append(f'{b.number:4d}  {b.name:24s} file {b.file:4d} '
                             f'{sdat.file_size_of(b.file):7d} B  wave archives '
                             f'{b.wavearcs}')
    elif kind == 'wavearc':
        for w in sdat.wavearc:
            if w:
                lines.append(f'{w.number:4d}  {w.name:24s} file {w.file:4d} '
                             f'{sdat.file_size_of(w.file):8d} B')
    else:
        for n, name in sorted(sdat.names.get(kind, {}).items()):
            lines.append(f'{n:4d}  {name}')
    return '\n'.join(lines)


def main(argv):
    if not argv or argv[0] not in ('--info', '--list'):
        print('usage: aa_sdat.py --info | --list [seq|bank|wavearc|player]',
              file=sys.stderr)
        return 2
    try:
        sdat = Sdat(Rom.open().file('/sound_data.sdat'))
    except (RomError, SdatError) as e:
        print(f'aa_sdat: {e}', file=sys.stderr)
        return 1
    if argv[0] == '--info':
        print(info(sdat))
    else:
        print(listing(sdat, argv[1] if len(argv) > 1 else 'seq'))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

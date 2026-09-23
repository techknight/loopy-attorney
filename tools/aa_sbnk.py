#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The SDAT's banks and waves: what each program a sequence plays sounds
like, as far as the archive says.

    python3 tools/aa_sbnk.py --programs     # every program cases 1-4's sequences play, resolved
    python3 tools/aa_sbnk.py --waves        # the distinct waves behind them: the instrument list
    python3 tools/aa_sbnk.py --bank N       # one bank's instruments

    from aa_sbnk import Banks
    banks = Banks(sdat)
    banks.program(bank, prog)   # -> Instrument, or None
    banks.wave(arc, index)      # -> Wave header

An SBNK is a table of instruments, one a program number. Each is a
single wave (type 1; 2 and 3 are the DS's square and noise generators,
4 a direct wave), a drum set (16: one wave record a key over a range)
or a key split (17: up to eight regions by top key). A wave record
names its wave as (archive slot, wave index) -- the slot indexes the
bank's own list of wave archives -- with the key the sample sounds at,
an attack / decay / sustain / release and a pan. A SWAR is a table of
waves; each wave's 12-byte header gives its coding (PCM8, PCM16 or
ADPCM), whether it loops, its sample rate, its loop point and length
in 32-bit words.

Every sequence here has its own bank, but the banks share one big
archive (WAVE_AGB_BGM, slot 0 of every music bank) and add a small one
of their own, so **the wave, not the program number, is the unit an
instrument map should key on**: two programs on the same wave are one
instrument. `--waves` lists those, with the programs and sequences
that play them and how (notes, key range, mean gate), which is the
brief assets/audio/instruments.toml is written from.
"""
import collections
import struct
import sys

import aa_seq
from aa_rom import Rom, RomError
from aa_sdat import Sdat

TYPES = {0: 'empty', 1: 'pcm', 2: 'psg', 3: 'noise', 4: 'direct', 5: 'null',
         16: 'drums', 17: 'split'}
CODINGS = {0: 'pcm8', 1: 'pcm16', 2: 'adpcm'}

Region = collections.namedtuple('Region', 'low high type swav swar note attack decay sustain release pan')
Wave = collections.namedtuple('Wave', 'coding loops rate timer loop_words length_words data_at')


class BankError(Exception):
    pass


class Instrument:
    """One program: its type and its regions (one for a single wave)."""
    __slots__ = ('bank', 'number', 'type', 'regions')

    def __init__(self, bank, number, type_, regions):
        self.bank, self.number, self.type, self.regions = bank, number, type_, regions

    def region_for(self, key):
        for r in self.regions:
            if r.low <= key <= r.high:
                return r
        return None


def _params(data, at):
    swav, swar, note, a, d, s, r, pan = struct.unpack_from('<HHBBBBBB', data, at)
    return swav, swar, note, a, d, s, r, pan


def parse_sbnk(data, bank_number):
    if data[:4] != b'SBNK' or data[16:20] != b'DATA':
        raise BankError(f'bank {bank_number}: not an SBNK')
    count = struct.unpack_from('<I', data, 0x38)[0]
    out = {}
    for n in range(count):
        type_, off = struct.unpack_from('<BH', data, 0x3C + 4 * n)
        if type_ == 0:
            continue
        regions = []
        if type_ < 16:
            swav, swar, note, a, d, s, r, pan = _params(data, off)
            regions.append(Region(0, 127, type_, swav, swar, note, a, d, s, r, pan))
        elif type_ == 16:
            low, high = data[off], data[off + 1]
            at = off + 2
            for key in range(low, high + 1):
                t = struct.unpack_from('<H', data, at)[0]
                swav, swar, note, a, d, s, r, pan = _params(data, at + 2)
                regions.append(Region(key, key, t, swav, swar, note, a, d, s, r, pan))
                at += 12
        elif type_ == 17:
            tops = data[off:off + 8]
            at = off + 8
            low = 0
            for i in range(8):
                if tops[i] == 0:
                    break
                t = struct.unpack_from('<H', data, at)[0]
                swav, swar, note, a, d, s, r, pan = _params(data, at + 2)
                regions.append(Region(low, tops[i], t, swav, swar, note, a, d, s, r, pan))
                low = tops[i] + 1
                at += 12
        else:
            raise BankError(f'bank {bank_number} program {n}: instrument type {type_}')
        out[n] = Instrument(bank_number, n, type_, regions)
    return out


def parse_swar(data, arc_number):
    if data[:4] != b'SWAR' or data[16:20] != b'DATA':
        raise BankError(f'wave archive {arc_number}: not a SWAR')
    count = struct.unpack_from('<I', data, 0x38)[0]
    out = []
    for n in range(count):
        off = struct.unpack_from('<I', data, 0x3C + 4 * n)[0]
        coding, loops, rate, timer, loop_words, length_words = struct.unpack_from('<BBHHHI', data, off)
        out.append(Wave(coding, loops, rate, timer, loop_words, length_words, off + 12))
    return out


class Banks:
    def __init__(self, sdat):
        self.sdat = sdat
        self._banks = {}
        self._arcs = {}

    def bank(self, n):
        if n not in self._banks:
            b = self.sdat.bank[n]
            if b is None:
                raise BankError(f'no bank {n}')
            self._banks[n] = (parse_sbnk(self.sdat.file(b.file), n), list(b.wavearcs))
        return self._banks[n]

    def program(self, bank, prog):
        insts, _arcs = self.bank(bank)
        return insts.get(prog)

    def arc(self, n):
        if n not in self._arcs:
            a = self.sdat.wavearc[n]
            if a is None:
                raise BankError(f'no wave archive {n}')
            self._arcs[n] = parse_swar(self.sdat.file(a.file), n)
        return self._arcs[n]

    def wave_id(self, bank, region):
        """(archive number, wave index) for a region of a bank's program."""
        _insts, arcs = self.bank(bank)
        if region.swar >= len(arcs):
            raise BankError(f'bank {bank}: wave archive slot {region.swar} of {len(arcs)}')
        return arcs[region.swar], region.swav

    def wave(self, arc, index):
        waves = self.arc(arc)
        if index >= len(waves):
            raise BankError(f'wave archive {arc}: wave {index} of {len(waves)}')
        return waves[index]

    def wave_data(self, arc, index):
        w = self.wave(arc, index)
        data = self.sdat.file(self.sdat.wavearc[arc].file)
        n = (w.loop_words + w.length_words) * 4
        return data[w.data_at:w.data_at + n]


def wave_ms(w):
    """The wave's length in milliseconds, loop point included."""
    words = w.loop_words + w.length_words
    if w.coding == 0:
        samples = words * 4
    elif w.coding == 1:
        samples = words * 2
    else:
        samples = (words * 4 - 4) * 2
    return 1000.0 * samples / w.rate if w.rate else 0.0


def loop_ms(w):
    if not w.loops:
        return 0.0
    if w.coding == 0:
        samples = w.length_words * 4
    elif w.coding == 1:
        samples = w.length_words * 2
    else:
        samples = w.length_words * 8
    return 1000.0 * samples / w.rate if w.rate else 0.0


# -- the uses ----------------------------------------------------------------

def uses(seqs, banks):
    """-> {(arc, wave): {'programs': {(bank, prog)}, 'seqs': {n: [keys, gates]},
    'regions': {Region}}} over every note the sequences play."""
    out = {}
    unresolved = []
    for n, s in sorted(seqs.items()):
        prog = {}
        for e in s.events:
            if e.kind == 'prog':
                prog[e.ch] = (e.b, e.a)
            elif e.kind == 'note':
                bank, p = prog.get(e.ch, (0, 0))
                bank = s.bank if bank == 0 else bank
                inst = banks.program(bank, p)
                if inst is None:
                    unresolved.append((n, bank, p))
                    continue
                r = inst.region_for(e.a)
                if r is None:
                    unresolved.append((n, bank, p, e.a))
                    continue
                if r.type in (2, 3):
                    wid = ('psg' if r.type == 2 else 'noise', r.swav)
                else:
                    wid = banks.wave_id(bank, r)
                u = out.setdefault(wid, {'programs': set(), 'seqs': {}, 'regions': set()})
                u['programs'].add((bank, p, inst.type))
                u['regions'].add(r)
                keys, gates = u['seqs'].setdefault(n, ([], []))
                keys.append(e.a)
                gates.append(e.gate)
    return out, unresolved


def report_programs(seqs, banks):
    for n, s in sorted(seqs.items()):
        print(f'sequence {n} {s.name} (bank {s.bank}):')
        prog = {}
        played = collections.OrderedDict()
        for e in s.events:
            if e.kind == 'prog':
                prog[e.ch] = (e.b, e.a)
            elif e.kind == 'note':
                bank, p = prog.get(e.ch, (0, 0))
                bank = s.bank if bank == 0 else bank
                played.setdefault((bank, p), []).append(e)
        for (bank, p), notes in played.items():
            inst = banks.program(bank, p)
            if inst is None:
                print(f'  program {p}: NOT IN BANK {bank}')
                continue
            keys = [e.a for e in notes]
            gate = sum(e.gate for e in notes) / len(notes)
            desc = TYPES.get(inst.type, str(inst.type))
            if inst.type < 16:
                r = inst.regions[0]
                if r.type in (2, 3):
                    w = f'{TYPES[r.type]} {r.swav}'
                else:
                    arc, idx = banks.wave_id(bank, r)
                    wv = banks.wave(arc, idx)
                    w = (f'wave {arc}:{idx} {CODINGS.get(wv.coding, "?")} {wv.rate} Hz '
                         f'{wave_ms(wv):.0f} ms{" loop" if wv.loops else ""} at key {r.note}')
                env = f'A{r.attack} D{r.decay} S{r.sustain} R{r.release}'
            else:
                w = f'{len(inst.regions)} regions'
                env = ''
            print(f'  program {p:3d} {desc:6s} {w}  {env}  '
                  f'-- {len(notes)} notes, keys {min(keys)}-{max(keys)}, mean gate {gate:.0f}')


def report_waves(seqs, banks):
    u, unresolved = uses(seqs, banks)
    print(f'{len(u)} distinct waves behind every note cases 1-4 play\n')
    rows = []
    for wid, d in u.items():
        notes = sum(len(k) for k, _g in d['seqs'].values())
        keys = [k for ks, _g in d['seqs'].values() for k in ks]
        gates = [g for _k, gs in d['seqs'].values() for g in gs]
        rows.append((-notes, wid, d, keys, gates))
    rows.sort(key=lambda r: (r[0], str(r[1])))
    for _neg, wid, d, keys, gates in rows:
        if isinstance(wid[0], str):
            head = f'{wid[0]} {wid[1]}'
        else:
            wv = banks.wave(*wid)
            head = (f'wave {wid[0]:2d}:{wid[1]:3d} {CODINGS.get(wv.coding, "?"):5s} '
                    f'{wv.rate:5d} Hz {wave_ms(wv):6.0f} ms'
                    + (f' loop {loop_ms(wv):5.0f} ms' if wv.loops else '     one-shot'))
        r = sorted(d['regions'], key=lambda r: (r.note, r.attack))[0]
        progs = ' '.join(f'{b}:{p}' + ('d' if t == 16 else 's' if t == 17 else '')
                         for b, p, t in sorted(d['programs']))
        seqn = ' '.join(str(n) for n in sorted(d['seqs']))
        print(f'{head}  key {r.note:3d} A{r.attack} D{r.decay} S{r.sustain} R{r.release}  '
              f'{-_neg:5d} notes {min(keys):3d}-{max(keys):3d} gate {sum(gates) / len(gates):5.0f}')
        print(f'      programs {progs}')
        print(f'      sequences {seqn}')
    if unresolved:
        print(f'\n{len(unresolved)} notes on programs the banks do not resolve:')
        for x in unresolved[:20]:
            print('  ', x)


def main(argv):
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_sbnk: {e}', file=sys.stderr)
        return 1
    sdat = Sdat(rom.file('/sound_data.sdat'))
    banks = Banks(sdat)
    if argv == ['--programs']:
        report_programs(aa_seq.load_sequences(rom, sdat), banks)
        return 0
    if argv == ['--waves']:
        report_waves(aa_seq.load_sequences(rom, sdat), banks)
        return 0
    if len(argv) == 2 and argv[0] == '--bank':
        n = int(argv[1], 0)
        insts, arcs = banks.bank(n)
        print(f'bank {n} {sdat.bank[n].name}: {len(insts)} instruments, wave archives {arcs}')
        for p, inst in sorted(insts.items()):
            print(f'  program {p:3d} {TYPES.get(inst.type, inst.type):6s}')
            for r in inst.regions:
                if r.type in (2, 3):
                    print(f'    keys {r.low:3d}-{r.high:3d} {TYPES[r.type]} {r.swav}')
                    continue
                arc, idx = banks.wave_id(n, r)
                wv = banks.wave(arc, idx)
                print(f'    keys {r.low:3d}-{r.high:3d} wave {arc}:{idx} {CODINGS.get(wv.coding, "?")} '
                      f'{wv.rate} Hz {wave_ms(wv):.0f} ms{" loop" if wv.loops else ""} '
                      f'at key {r.note} A{r.attack} D{r.decay} S{r.sustain} R{r.release} pan {r.pan}')
        return 0
    print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

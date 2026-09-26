#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The SSEQ sequences followed: every track's notes on a tick line.

    from aa_seq import load_sequences, Sequence
    seqs = load_sequences()          # the 84 cases 1-4 use, by number
    s.events                         # [Event]: note / prog / bend / tempo / cc, by tick
    s.seconds(t)                     # wall time of tick t through the tempo map
    s.loop_start, s.loop_end, s.end  # ticks; None when the song does not loop

    python3 tools/aa_seq.py --check          # follow every sequence; the tracks' loops must agree
    python3 tools/aa_seq.py --seq N          # one sequence's events
    python3 tools/aa_seq.py --summary        # a line a sequence

tools/aa_sseq.py decodes a sequence's byte-code straight through, which
is right for counting and wrong for playing: an SSEQ is a program. Track
0 starts at byte 0; `0xFE` says which tracks exist and `0x93` opens each
at its offset; every track then runs its own commands, keeping its own
tick, and the tracks play together. This follows them. What it keeps is
what the uPD937 bake can use (tools/aa_audio.py): notes with their gate,
program changes, pitch bends, the tempo, and the volume, expression and
pan controllers for the record; what it drops it counts.

The sequencer's rules (Nintendo's format, as every decoder reads it):

  * a note is key, velocity, duration; **note-wait is off** at a track's
    start, so a note does not move the track's tick -- rests (`0x80`) do
    -- and `0xC7` with a non-zero argument turns it on, when the track
    waits the note's duration before its next command;
  * 48 ticks a quarter note; the tempo (`0xE1`, beats a minute, 16-bit)
    is one timeline for the song, so a tick lasts 60 / (bpm * 48) s;
  * `0x81`'s variable-length argument is program | bank << 7 (the bank
    the sequence's own record names is the one every sequence here
    uses: none selects another);
  * `0x94` jumps; a jump back over ground a track has already covered is
    that track's loop, and the song's loop is where its tracks agree;
  * `0x95` calls and `0xFD` returns (a stack); `0xD4` n / `0xFC` repeat
    a stretch n times (n = 0: for ever, which is a loop too);
  * `0xC3` transposes the notes after it; `0xC4` is the bend, a signed
    byte over the range `0xC5` gives (two semitones unless changed);
  * the prefixes `0xA0` (random), `0xA1` (variable) and `0xA2` (if) are
    refused: none of the 84 sequences uses one as a command.

Nothing derived from the ROM is written by this tool.
"""
import hashlib
import sys

import aa_census
from aa_rom import Rom, RomError
from aa_sdat import Sdat
from aa_sseq import FIXED, PREFIX, SseqError, bytecode, varlen

PPQN = 48
DEFAULT_BPM = 120
MAX_STEPS = 400000          # a runaway track (a loop with no exit) stops here


class SeqError(Exception):
    pass


class Event:
    """One event on the song's tick line. kind: note (a key, b velocity,
    gate ticks) | prog (a program, b bank) | bend (a: 0..127, 64 centred)
    | tempo (a bpm) | cc (a: 7 volume, 11 expression, 10 pan; b value)."""
    __slots__ = ('t', 'kind', 'ch', 'a', 'b', 'gate')

    def __init__(self, t, kind, ch, a, b=0, gate=0):
        self.t, self.kind, self.ch, self.a, self.b, self.gate = t, kind, ch, a, b, gate

    def line(self):
        if self.kind == 'note':
            return f'{self.t:6d} tr{self.ch:2d} note {self.a:3d} vel {self.b:3d} gate {self.gate:4d}'
        if self.kind == 'prog':
            return f'{self.t:6d} tr{self.ch:2d} program {self.a} bank {self.b}'
        if self.kind == 'bend':
            return f'{self.t:6d} tr{self.ch:2d} bend {self.a - 64:+d}/64'
        if self.kind == 'tempo':
            return f'{self.t:6d} tr{self.ch:2d} tempo {self.a}'
        return f'{self.t:6d} tr{self.ch:2d} cc {self.a} = {self.b}'


class Track:
    __slots__ = ('n', 'pos', 't', 'prog', 'bank', 'transpose', 'wait', 'bend_range',
                 'stack', 'loops', 'seen', 'loop_start', 'loop_end', 'end', 'done')

    def __init__(self, n, pos):
        self.n, self.pos, self.t = n, pos, 0
        self.prog, self.bank, self.transpose, self.wait, self.bend_range = 0, 0, 0, False, 2
        self.stack, self.loops, self.seen = [], [], {}
        self.loop_start = self.loop_end = self.end = None
        self.done = False


class Sequence:
    def __init__(self, number, name, data, bank):
        self.index = number
        self.name = name
        self.bank = bank
        self.code = bytecode(data)
        self.events = []
        self.tempo = []                 # [(tick, bpm)] in tick order
        self.tracks = []
        self.loop_start = self.loop_end = self.end = None
        self.dropped = {}               # command -> count of what the bake cannot use
        self.notes_at = {}              # tick -> notes, for the record
        self.parse()

    # -- following ---------------------------------------------------------

    def parse(self):
        code = self.code
        tracks = [Track(0, 0)]
        # 0xFE and the 0x93s come first in track 0; follow track 0 alone
        # until its first timed command, opening the others as they come.
        for tr in tracks:
            self.follow(tr, tracks)
        self.tracks = tracks
        # Tempo writes in byte order (tracks are followed in order): at a
        # tick with more than one, the later is the one in force. Nearly
        # every sequence sets 120 and then its real tempo at tick 0, and
        # sorting the (tick, bpm) pairs kept whichever was larger -- the
        # intro's BGM023 baked at 120 for its 74 and ran out 16 s early,
        # with eleven other songs too fast.
        last = {}
        for t, bpm in self.tempo:
            last[t] = bpm
        self.tempo = sorted(last.items())
        if not self.tempo or self.tempo[0][0] > 0:
            self.tempo.insert(0, (0, DEFAULT_BPM))
        self.events.sort(key=lambda e: (e.t, e.ch, e.kind == 'note'))
        loops = [(tr.loop_start, tr.loop_end) for tr in tracks if tr.loop_end is not None]
        if loops:
            starts = sorted({a for a, _b in loops})
            ends = sorted({b for _a, b in loops})
            self.loop_start, self.loop_end = loops[0]
            self.loop_agree = len(starts) == 1 and len(ends) == 1
            self.loop_points = (starts, ends)
        else:
            self.loop_agree = True
            self.loop_points = ([], [])
        ends = [tr.end for tr in tracks if tr.end is not None]
        self.end = max(ends) if ends else None

    def follow(self, tr, tracks):
        code = self.code
        steps = 0
        while not tr.done:
            steps += 1
            if steps > MAX_STEPS:
                raise SeqError(f'track {tr.n} runs away at {tr.pos:#x}')
            if tr.pos >= len(code):
                raise SeqError(f'track {tr.n} ran off the end')
            at = tr.pos
            if at not in tr.seen:
                tr.seen[at] = tr.t          # the tick this byte first ran at
            cmd = code[tr.pos]
            tr.pos += 1
            if cmd in PREFIX:
                raise SeqError(f'track {tr.n}: prefix {cmd:#04x} at {at:#x}')
            if cmd < 0x80:
                vel = code[tr.pos]
                tr.pos += 1
                dur, tr.pos = varlen(code, tr.pos)
                key = cmd + tr.transpose
                self.events.append(Event(tr.t, 'note', tr.n, key, vel, dur))
                if tr.wait:
                    tr.t += dur
                continue
            if cmd not in FIXED:
                raise SeqError(f'track {tr.n}: unknown command {cmd:#04x} at {at:#x}')
            n, has_var = FIXED[cmd]
            args = list(code[tr.pos:tr.pos + n])
            if len(args) != n:
                raise SeqError(f'track {tr.n}: command {cmd:#04x} at {at:#x} ran off the end')
            tr.pos += n
            if has_var:
                v, tr.pos = varlen(code, tr.pos)
                args.append(v)
            self.command(tr, tracks, at, cmd, args)

    def command(self, tr, tracks, at, cmd, args):
        if cmd == 0x80:                             # rest
            tr.t += args[0]
        elif cmd == 0x81:                           # program | bank << 7
            tr.prog, tr.bank = args[0] & 0x7F, args[0] >> 7
            self.events.append(Event(tr.t, 'prog', tr.n, tr.prog, tr.bank))
        elif cmd == 0x93:                           # open track n at a 3-byte offset
            n = args[0]
            off = args[1] | args[2] << 8 | args[3] << 16
            if any(t.n == n for t in tracks):
                raise SeqError(f'track {n} opened twice')
            tracks.append(Track(n, off))
        elif cmd == 0x94:                           # jump
            off = args[0] | args[1] << 8 | args[2] << 16
            if off in tr.seen:                      # back over covered ground: the loop
                tr.loop_start, tr.loop_end = tr.seen[off], tr.t
                tr.done = True
            else:
                tr.pos = off
        elif cmd == 0x95:                           # call
            off = args[0] | args[1] << 8 | args[2] << 16
            if len(tr.stack) > 32:
                raise SeqError(f'track {tr.n}: calls nest too deep at {at:#x}')
            tr.stack.append(tr.pos)
            tr.pos = off
        elif cmd == 0xFD:                           # return
            if not tr.stack:
                raise SeqError(f'track {tr.n}: return with nothing to return to at {at:#x}')
            tr.pos = tr.stack.pop()
        elif cmd == 0xD4:                           # loop start, n times (0: for ever)
            tr.loops.append([tr.pos, args[0], tr.t])
        elif cmd == 0xFC:                           # loop end
            if not tr.loops:
                raise SeqError(f'track {tr.n}: loop end with no start at {at:#x}')
            top = tr.loops[-1]
            if top[1] == 0:                         # for ever: the track's loop
                tr.loop_start, tr.loop_end = top[2], tr.t
                tr.done = True
            elif top[1] > 1:
                top[1] -= 1
                tr.pos = top[0]
            else:
                tr.loops.pop()
        elif cmd == 0xFF:                           # end of track
            tr.end = tr.t
            tr.done = True
        elif cmd == 0xFE:                           # the track mask: informational
            pass
        elif cmd == 0xC3:                           # transpose (signed)
            tr.transpose = args[0] - 256 if args[0] >= 128 else args[0]
        elif cmd == 0xC7:                           # note wait
            tr.wait = args[0] != 0
        elif cmd == 0xC5:                           # bend range, semitones
            tr.bend_range = args[0]
        elif cmd == 0xC4:                           # bend, signed byte over the range
            v = args[0] - 256 if args[0] >= 128 else args[0]
            # to a MIDI-style 7-bit MSB over two semitones (the synth's)
            semis = v * tr.bend_range / 128.0
            msb = int(round(64 + semis * 32))
            self.events.append(Event(tr.t, 'bend', tr.n, max(0, min(127, msb)), v))
        elif cmd == 0xE1:                           # tempo, 16-bit
            bpm = args[0] | args[1] << 8
            self.tempo.append((tr.t, bpm))
            self.events.append(Event(tr.t, 'tempo', tr.n, bpm))
        elif cmd == 0xC1:                           # volume
            self.events.append(Event(tr.t, 'cc', tr.n, 7, args[0]))
        elif cmd == 0xD5:                           # expression
            self.events.append(Event(tr.t, 'cc', tr.n, 11, args[0]))
        elif cmd == 0xC0:                           # pan
            self.events.append(Event(tr.t, 'cc', tr.n, 10, args[0]))
        else:                                       # envelopes, modulation, priority, ...
            self.dropped[cmd] = self.dropped.get(cmd, 0) + 1

    # -- reading -----------------------------------------------------------

    def seconds(self, ticks):
        """Wall time of a tick count through the tempo map."""
        s = 0.0
        for i, (t0, bpm) in enumerate(self.tempo):
            if ticks <= t0:
                break
            t1 = self.tempo[i + 1][0] if i + 1 < len(self.tempo) else ticks
            n = min(ticks, t1) - t0
            if n > 0:
                s += n * 60.0 / (bpm * PPQN)
        return s

    def notes(self):
        return [e for e in self.events if e.kind == 'note']

    def channels(self):
        return sorted({e.ch for e in self.events if e.kind == 'note'})

    def programs(self):
        return sorted({(e.b, e.a) for e in self.events if e.kind == 'prog'})

    def length(self):
        return self.loop_end if self.loop_end is not None else (self.end or 0)

    def canonical(self):
        lines = [f'seq {self.index} bank {self.bank} loop {self.loop_start} {self.loop_end} end {self.end}']
        lines += [e.line() for e in self.events]
        return '\n'.join(lines) + '\n'

    def sha1(self):
        return hashlib.sha1(self.canonical().encode('ascii')).hexdigest()


def load_sequences(rom=None, sdat=None):
    """-> {number: Sequence} for every sequence cases 1-4 use (the tracks,
    and the effects with the English voice clips in their place)."""
    if rom is None:
        rom = Rom.open()
    if sdat is None:
        sdat = Sdat(rom.file('/sound_data.sdat'))
    tracks, effects = aa_census.sound(rom)
    ids = sorted(set(tracks) | {aa_census.VOICE_CLIPS.get(e, e) for e in effects})
    out = {}
    for n in ids:
        s = sdat.seq[n] if n < len(sdat.seq) else None
        if s is None:
            continue
        out[n] = Sequence(n, s.name, sdat.file(s.file), s.bank)
    return out


def summary(seqs):
    for n, s in sorted(seqs.items()):
        loop = (f'loop {s.loop_start}-{s.loop_end}' if s.loop_end is not None
                else f'end {s.end}') + ('' if s.loop_agree else ' DISAGREE')
        progs = ' '.join(f'{b}:{p}' for b, p in s.programs())
        print(f'{n:3d} {s.name:8s} bank {s.bank:2d} tracks {len(s.tracks):2d} '
              f'notes {len(s.notes()):5d} {s.seconds(s.length()):6.1f} s  {loop:18s} progs {progs}')


def check(seqs):
    """-> the number of sequences with no notes, which is what fails; a
    loop the tracks place a few ticks apart (a pickup) is said, and the
    bake takes the first track's."""
    bad = warned = 0
    for n, s in sorted(seqs.items()):
        if not s.loop_agree:
            starts, ends = s.loop_points
            print(f'  sequence {n} ({s.name}): the tracks loop at different ticks: '
                  f'starts {starts} ends {ends} (a pickup; the first track\'s taken)')
            warned += 1
        if not s.notes():
            print(f'  sequence {n} ({s.name}): no notes')
            bad += 1
    print(f'aa_seq: {len(seqs)} sequences followed, {warned} with a pickup in their loop, '
          f'{bad} without notes')
    return bad


def main(argv):
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_seq: {e}', file=sys.stderr)
        return 1
    try:
        seqs = load_sequences(rom)
    except (SeqError, SseqError) as e:
        print(f'aa_seq: {e}', file=sys.stderr)
        return 1
    if argv == ['--check']:
        return 1 if check(seqs) else 0
    if argv == ['--summary']:
        summary(seqs)
        return 0
    if len(argv) == 2 and argv[0] == '--seq':
        s = seqs.get(int(argv[1], 0))
        if s is None:
            print('aa_seq: not a sequence cases 1-4 use', file=sys.stderr)
            return 1
        print(f'sequence {s.index} {s.name}: bank {s.bank}, {len(s.tracks)} tracks, '
              f'loop {s.loop_start}-{s.loop_end}, end {s.end}, tempo {s.tempo}')
        for e in s.events:
            print('  ' + e.line())
        if s.dropped:
            print('  dropped: ' + ' '.join(f'{c:02X}x{k}' for c, k in sorted(s.dropped.items())))
        return 0
    print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

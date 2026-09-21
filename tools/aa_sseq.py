#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The Nintendo SSEQ sequences, decoded, and what they would cost re-baked.

    python3 tools/aa_sseq.py --check          # decode every sequence
    python3 tools/aa_sseq.py --seq N          # one sequence's events
    python3 tools/aa_sseq.py --bake           # the cases 1-4 estimate
    python3 tools/aa_sseq.py --maps           # the instrument and gesture maps

An SSEQ is byte-code for Nintendo's sequencer: one byte of command, then
its arguments, with a variable-length integer for every duration.  The
game starts a track by sequence number (`aa_sdat.py`), so the set the port
needs is the set `aa_census.py --sound` lists.

**Why this exists.** The budget carries 157,286 bytes for audio as a
reserve, on the argument that a synth with no samples stores far less than
the DS does.  That is the third number decision D10 needs and the only one
still missing, so it wants measuring rather than asserting.  What this
tool gives is the *sequence* side of it: how many notes and controllers
cases 1-4's music actually contains, and what those come to in a format
the Loopy could play.  The instrument mapping and the uPD937 bake proper
are M7 (notes: `docs\\audio*.md` in LoopyShanghai is the worked example).

The estimate is deliberately plain and stated in the open, because a
number nobody can check is worse than a reserve:

  * a note is 4 bytes -- delta time, key, duration, and an instrument or
    velocity byte -- which is what a note-only synth needs;
  * a controller the uPD937 can honour (tempo, program change) is 3;
  * everything the synth cannot do -- pan, volume, pitch bend, modulation,
    envelopes, expression -- costs nothing because it is dropped, and
    `DIFFERENCES.md` already says so;
  * loops and calls are kept as 3-byte marks rather than unrolled.
"""
import sys

import aa_census
from aa_rom import Rom, RomError
from aa_sdat import Sdat

# One entry a command: how many fixed bytes of argument follow, and whether
# a variable-length integer follows those.  From the format's own command
# set; `None` means the command is handled specially.
FIXED = {
    0x80: (0, True),        # rest
    0x81: (0, True),        # program change
    0x93: (4, False),       # open track: track number, 3-byte offset
    0x94: (3, False),       # jump
    0x95: (3, False),       # call
    0xC0: (1, False), 0xC1: (1, False), 0xC2: (1, False), 0xC3: (1, False),
    0xC4: (1, False), 0xC5: (1, False), 0xC6: (1, False), 0xC7: (1, False),
    0xC8: (1, False), 0xC9: (1, False), 0xCA: (1, False), 0xCB: (1, False),
    0xCC: (1, False), 0xCD: (1, False), 0xCE: (1, False), 0xCF: (1, False),
    0xD0: (1, False), 0xD1: (1, False), 0xD2: (1, False), 0xD3: (1, False),
    0xD4: (1, False), 0xD5: (1, False), 0xD6: (1, False),
    0xE0: (2, False), 0xE1: (2, False), 0xE3: (2, False),
    0xFC: (0, False),       # loop end
    0xFD: (0, False),       # return
    0xFE: (2, False),       # allocate tracks
    0xFF: (0, False),       # end of track
}
# Variable operations: a variable number then a 16-bit value.
for _op in range(0xB0, 0xBE):
    FIXED[_op] = (3, False)

PREFIX = {0xA0, 0xA1, 0xA2}     # random / variable / conditional prefixes

# What the port keeps, for the estimate.
NOTE_BYTES = 4
KEPT_CONTROLLERS = {0x81, 0xE1}         # program change, tempo
CONTROLLER_BYTES = 3
MARK_BYTES = 3                          # a loop or call mark
MARKS = {0x94, 0x95, 0xD4, 0xFC, 0xFD}


class SseqError(Exception):
    """The sequence did not decode."""


def bytecode(data):
    """-> the byte-code inside an SSEQ container.

    A sequence in the archive is a whole file: "SSEQ", the `0xFFFE` mark, a
    header, then one "DATA" block whose word at +8 is where the byte-code
    starts (0x1C in this game).  Decoding from byte 0 instead reads the
    header as commands, which is wrong in a way that still half-works --
    43 of the game's 173 sequences decoded that way before this existed.
    """
    if len(data) < 0x1C or data[:4] != b'SSEQ':
        raise SseqError('not an SSEQ container')
    if data[16:20] != b'DATA':
        raise SseqError('no DATA block')
    size = int.from_bytes(data[20:24], 'little')
    start = int.from_bytes(data[24:28], 'little')
    if not 0 < start <= len(data):
        raise SseqError(f'the byte-code starts outside the file ({start:#x})')
    end = min(len(data), 16 + size) if size else len(data)
    return data[start:end]


def varlen(data, i):
    """-> (value, next index) for the format's variable-length integer."""
    v = 0
    for _ in range(4):
        if i >= len(data):
            raise SseqError('a variable-length integer ran off the end')
        b = data[i]
        i += 1
        v = (v << 7) | (b & 0x7F)
        if not b & 0x80:
            return v, i
    raise SseqError('a variable-length integer ran longer than four bytes')


def events(data):
    """-> [(offset, command, [args])] for one SSEQ's byte-code.

    Decoded straight through rather than followed, so every byte is
    accounted for exactly once and a wrong length shows up immediately as
    an unknown command.
    """
    out, i = [], 0
    while i < len(data):
        at = i
        # The block is padded to a four-byte boundary after the last
        # end-of-track, and the padding is zeros -- which decode as a note
        # of key 0 and run off the end. Stop when nothing but zeros is
        # left; a real note of key 0 is always followed by a velocity and
        # a duration, so it cannot look like this.
        if data[i] == 0 and not any(data[i:]):
            break
        cmd = data[i]
        i += 1
        while cmd in PREFIX:            # a prefix modifies the next command
            cmd = data[i]
            i += 1
        if cmd < 0x80:                  # a note: velocity, then a duration
            if i >= len(data):
                raise SseqError('a note ran off the end')
            vel = data[i]
            i += 1
            dur, i = varlen(data, i)
            out.append((at, cmd, [vel, dur]))
            continue
        if cmd not in FIXED:
            raise SseqError(f'unknown command {cmd:#04x} at {at:#x}')
        n, has_var = FIXED[cmd]
        args = list(data[i:i + n])
        if len(args) != n:
            raise SseqError(f'command {cmd:#04x} at {at:#x} ran off the end')
        i += n
        if has_var:
            v, i = varlen(data, i)
            args.append(v)
        out.append((at, cmd, args))
    return out


def measure(evs):
    """-> (notes, kept controllers, marks, dropped) for one sequence."""
    notes = kept = marks = dropped = 0
    for _at, cmd, _a in evs:
        if cmd < 0x80:
            notes += 1
        elif cmd in KEPT_CONTROLLERS:
            kept += 1
        elif cmd in MARKS:
            marks += 1
        elif cmd in (0xFE, 0xFF, 0x93):
            pass                        # structure, not sound
        else:
            dropped += 1
    return notes, kept, marks, dropped


def baked(evs):
    notes, kept, marks, _dropped = measure(evs)
    return notes * NOTE_BYTES + kept * CONTROLLER_BYTES + marks * MARK_BYTES


def check(sdat):
    """Decode every sequence in the archive; -> the number that failed."""
    ok = bad = 0
    for s in sdat.seq:
        if s is None:
            continue
        try:
            events(bytecode(sdat.file(s.file)))
            ok += 1
        except SseqError as e:
            bad += 1
            print(f'  sequence {s.number} ({s.name}): {e}', file=sys.stderr)
    print(f'aa_sseq: {ok} of {ok + bad} sequences decode')
    return bad


# The uPD937 has 110 preset instruments (LoopySoundlib docs/instruments.md),
# so one byte names any of them.
#
# **The unit of both maps is a program, not a sequence.**  Every effect in
# the census is itself an SSEQ, so its note data is already inside the
# 99,833 the bake measures; counting a phrase per effect as well would be
# counting the same sound twice.  What is *not* in that figure is what
# each program sounds like, and that splits in two:
#
#   * a **music** program becomes a uPD937 preset -- one byte, chosen by
#     ear.  That table is the instrument map.
#   * an **effect** program is a sampled voice the synth cannot play at
#     all (DIFFERENCES.md, Sound), so it becomes a short authored phrase.
#     That table is the gesture map.
#
# The voice clips are effects like any other here: sub_020258F4 swaps six
# effect IDs for SE0B0-SE0B5 when the language is English (docs
# sound_cmd.md), and they select their own programs, so they are already
# among the effect programs counted.
GESTURE_NOTES = 8               # a generous phrase for one sampled voice
GESTURE_OVERHEAD = 1            # its length byte


def programs(rom, sdat):
    """-> (programs the music selects, programs the effects select)."""
    tracks, effects = aa_census.sound(rom)
    out = []
    for ids in (tracks, effects):
        used = set()
        for n in ids:
            sq = sdat.seq[n] if n < len(sdat.seq) else None
            if sq is None:
                continue
            try:
                evs = events(bytecode(sdat.file(sq.file)))
            except SseqError:
                continue
            for _at, cmd, args in evs:
                if cmd == 0x81 and args:
                    used.add(args[-1])
        out.append(used)
    return out[0], out[1]


def maps(rom, sdat):
    music, effects = programs(rom, sdat)
    phrase = GESTURE_NOTES * NOTE_BYTES + GESTURE_OVERHEAD

    print('what the bake does not carry: what each program sounds like\n')
    print(f'  {"":34s}{"programs":>9s}{"bytes":>8s}')

    pairs = 2 * len(music)
    flat = (max(music) - min(music) + 1) if music else 0
    instr = min(pairs, flat) if music else 0
    print(f'  instrument map (music -> preset)  {len(music):9d}{instr:8d}')

    gest = len(effects) * phrase
    print(f'  gesture map (effect -> phrase)    {len(effects):9d}{gest:8d}')

    total = instr + gest
    print(f'  {"":34s}{"":9s}{"-" * 7:>8s}')
    print(f'  {"together":34s}{"":9s}{total:8d}')

    print(f'\n  the instrument map is {pairs} bytes as (program, preset) '
          f'pairs and\n  {flat} as a flat array over programs '
          f'{min(music) if music else 0}-{max(music) if music else 0}; '
          f'the cheaper is taken.')
    print(f'  a phrase is {GESTURE_NOTES} notes at {NOTE_BYTES} bytes plus '
          f'a length byte = {phrase}.')

    spare = 18570 - total
    print(f'\n  D10 left 18,570 spare. With the maps counted, '
          f'**{spare} is still spare**.')
    print('\n  This is the size of the tables, not their contents: which '
          'preset stands for\n  which program, and how each phrase goes, '
          'are authoring questions\n  (LoopyShanghai docs/audio*.md is the '
          'worked example).')
    return total


def bake(rom, sdat):
    tracks, effects = aa_census.sound(rom)
    print(f'{len(tracks)} tracks and {len(effects)} effects for cases 1-4\n')
    print(f'  {"":24s}{"DS bytes":>10s}{"notes":>8s}{"kept":>7s}'
          f'{"dropped":>9s}{"re-baked":>10s}')
    total_ds = total_new = 0
    for label, ids in (('music', tracks), ('effects', effects)):
        ds = new = notes = kept = dropped = 0
        for n in ids:
            s = sdat.seq[n] if n < len(sdat.seq) else None
            if s is None:
                continue
            data = sdat.file(s.file)
            try:
                evs = events(bytecode(data))
            except SseqError:
                continue
            a, b, _m, d = measure(evs)
            notes += a
            kept += b
            dropped += d
            ds += len(data)
            new += baked(evs)
        print(f'  {label:24s}{ds:10d}{notes:8d}{kept:7d}{dropped:9d}{new:10d}')
        total_ds += ds
        total_new += new
    print(f'  {"total":24s}{total_ds:10d}{"":8s}{"":7s}{"":9s}{total_new:10d}')
    print(f'\n  the budget reserves 157286 for audio; this estimate is '
          f'{total_new} ({total_new - 157286:+d})')
    print('  -- the sequence side only. Instrument and gesture maps, and '
          'the uPD937\n     bake proper, are M7.')


def main(argv):
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_sseq: {e}', file=sys.stderr)
        return 1
    sdat = Sdat(rom.file('/sound_data.sdat'))
    if argv == ['--check']:
        return 1 if check(sdat) else 0
    if argv == ['--maps']:
        maps(rom, sdat)
        return 0
    if argv == ['--bake']:
        bake(rom, sdat)
        return 0
    if len(argv) == 2 and argv[0] == '--seq':
        s = sdat.seq[int(argv[1])]
        if s is None:
            print('aa_sseq: no such sequence', file=sys.stderr)
            return 1
        for at, cmd, args in events(bytecode(sdat.file(s.file))):
            kind = 'note' if cmd < 0x80 else f'{cmd:#04x}'
            print(f'  {at:#06x}  {kind:6s} {args}')
        return 0
    print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

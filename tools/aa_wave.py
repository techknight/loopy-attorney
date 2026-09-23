#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The SDAT's waves decoded, and the numbers an instrument or effect
design is argued from.

    python3 tools/aa_wave.py --features           # every wave cases 1-4 play, by notes played
    python3 tools/aa_wave.py --effects            # the effects' waves, one an effect id
    python3 tools/aa_wave.py --wav ARC:INDEX out.wav   # one wave as a WAV, to listen to

    from aa_wave import decode, features
    samples = decode(banks, arc, index)     # -> [int] 16-bit
    features(samples, rate)                 # -> dict, see below

A SWAV is PCM8, PCM16 or the DS's IMA-ADPCM (4-bit nibbles after a
4-byte header of predictor and step index). What a design needs of it:

  * audible length: to -20 dB of the peak, in ms;
  * attack: ms to reach the peak's -3 dB;
  * the RMS envelope in 8 ms steps (the effect engine's unit);
  * a pitch at 10 / 50 / 90 % of the audible span, by autocorrelation on
    a 1024-sample window (lags 16..1024), with a confidence 0..1;
  * a spectral centroid over the fundamental: a brightness number;
  * for a looped wave, the loop's own period against the base key.

Pure Python, so the long waves are windowed rather than analysed whole.
Nothing derived from the ROM is written by this tool but the WAV the
user asks for, which goes where they say and never into the repo.
"""
import math
import struct
import sys

import aa_census
import aa_sbnk
import aa_seq
from aa_rom import Rom, RomError
from aa_sdat import Sdat

IMA_INDEX = [-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8]
IMA_STEP = [
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767]


def decode(banks, arc, index):
    """-> the wave's samples as signed 16-bit ints."""
    w = banks.wave(arc, index)
    raw = banks.wave_data(arc, index)
    if w.coding == 0:
        return [((b - 256) if b >= 128 else b) << 8 for b in raw]
    if w.coding == 1:
        return list(struct.unpack('<%dh' % (len(raw) // 2), raw[:len(raw) & ~1]))
    if w.coding != 2:
        raise aa_sbnk.BankError(f'wave {arc}:{index}: coding {w.coding}')
    pred, idx = struct.unpack_from('<hH', raw, 0)
    idx = min(88, max(0, idx & 0x7F))
    out = []
    for b in raw[4:]:
        for nib in (b & 15, b >> 4):
            step = IMA_STEP[idx]
            diff = step >> 3
            if nib & 1:
                diff += step >> 2
            if nib & 2:
                diff += step >> 1
            if nib & 4:
                diff += step
            pred = pred - diff if nib & 8 else pred + diff
            pred = max(-32768, min(32767, pred))
            idx = max(0, min(88, idx + IMA_INDEX[nib]))
            out.append(pred)
    return out


def rms_envelope(samples, rate, step_ms=8):
    n = max(1, int(rate * step_ms / 1000))
    env = []
    for i in range(0, len(samples), n):
        chunk = samples[i:i + n]
        env.append(math.sqrt(sum(s * s for s in chunk) / len(chunk)))
    return env


def autocorr_pitch(samples, rate, at, window=1024, lo=16, hi=1024):
    """(hz, confidence) of the strongest period in `window` samples at `at`."""
    seg = samples[at:at + window]
    if len(seg) < lo * 2 + 8:
        return 0.0, 0.0
    mean = sum(seg) / len(seg)
    seg = [s - mean for s in seg]
    e0 = sum(s * s for s in seg)
    if e0 <= 0:
        return 0.0, 0.0
    best, best_r = 0, 0.0
    hi = min(hi, len(seg) // 2)
    for lag in range(lo, hi):
        r = 0.0
        for i in range(len(seg) - lag):
            r += seg[i] * seg[i + lag]
        r /= e0
        if r > best_r:
            best, best_r = lag, r
    if best == 0:
        return 0.0, 0.0
    # the first strong peak, not the strongest: a lower harmonic of the
    # period wins ties, so walk down to the first lag within 85 % of best
    for lag in range(lo, best):
        r = 0.0
        for i in range(len(seg) - lag):
            r += seg[i] * seg[i + lag]
        r /= e0
        if r >= best_r * 0.85 and lag * 2 <= best + 2:
            best, best_r = lag, r
            break
    return rate / best, max(0.0, min(1.0, best_r))


def centroid(samples, rate, at, n=512):
    """Spectral centroid in Hz of n samples at `at`, by a plain DFT."""
    seg = samples[at:at + n]
    if len(seg) < 64:
        return 0.0
    n = len(seg)
    mean = sum(seg) / n
    seg = [(s - mean) * (0.5 - 0.5 * math.cos(2 * math.pi * i / n)) for i, s in enumerate(seg)]
    num = den = 0.0
    for k in range(1, n // 2):
        re = im = 0.0
        w = 2 * math.pi * k / n
        for i, s in enumerate(seg):
            re += s * math.cos(w * i)
            im -= s * math.sin(w * i)
        mag = math.hypot(re, im)
        num += mag * k * rate / n
        den += mag
    return num / den if den else 0.0


def midi_of(hz):
    return 69 + 12 * math.log2(hz / 440.0) if hz > 0 else 0.0


def features(samples, rate, loop_words=None, coding=None):
    peak = max((abs(s) for s in samples), default=0)
    env = rms_envelope(samples, rate)
    if not env or peak == 0:
        return {'length_ms': 0, 'audible_ms': 0, 'attack_ms': 0, 'env': env, 'pitch': [], 'centroid': 0}
    emax = max(env)
    thresh = emax / 10.0                                  # -20 dB
    last = max(i for i, e in enumerate(env) if e >= thresh)
    audible_ms = (last + 1) * 8
    first3 = next(i for i, e in enumerate(env) if e >= emax * 0.7)   # -3 dB
    attack_ms = first3 * 8
    span = int(rate * audible_ms / 1000)
    pitch = []
    for frac in (0.1, 0.5, 0.9):
        at = int(span * frac)
        hz, conf = autocorr_pitch(samples, rate, at)
        pitch.append((hz, conf))
    c = centroid(samples, rate, int(span * 0.5))
    return {'length_ms': int(1000 * len(samples) / rate), 'audible_ms': audible_ms,
            'attack_ms': attack_ms, 'env': env, 'pitch': pitch, 'centroid': c}


def describe(f, base_key=None):
    p = ' / '.join(f'{midi_of(hz):5.1f}({conf:.2f})' if hz else '  --  ' for hz, conf in f['pitch'])
    mid = f['pitch'][1][0] if f['pitch'] else 0
    bright = f['centroid'] / mid if mid else 0
    s = (f'{f["length_ms"]:5d} ms, audible {f["audible_ms"]:5d}, attack {f["attack_ms"]:3d}; '
         f'pitch (MIDI) at 10/50/90 %: {p}; centroid {f["centroid"]:5.0f} Hz')
    if bright:
        s += f' = {bright:.1f} x'
    if base_key is not None and mid:
        s += f'; sounds {midi_of(mid) - base_key:+.1f} from key {base_key}'
    return s


def wave_uses(seqs, banks):
    u, _unresolved = aa_sbnk.uses(seqs, banks)
    rows = []
    for wid, d in u.items():
        if isinstance(wid[0], str):
            continue
        notes = sum(len(k) for k, _g in d['seqs'].values())
        base = sorted(d['regions'], key=lambda r: (r.note, r.attack))[0].note
        rows.append((-notes, wid, base, sorted(d['seqs'])))
    rows.sort()
    return rows


def report_features(banks, seqs, limit=None):
    rows = wave_uses(seqs, banks)
    if limit:
        rows = rows[:limit]
    for neg, (arc, idx), base, seqn in rows:
        w = banks.wave(arc, idx)
        samples = decode(banks, arc, idx)
        f = features(samples, w.rate)
        loop = f'loop {aa_sbnk.loop_ms(w):.0f} ms' if w.loops else 'one-shot'
        print(f'wave {arc:2d}:{idx:3d} {aa_sbnk.CODINGS.get(w.coding, "?"):5s} {w.rate:5d} Hz {loop:12s} '
              f'{-neg:5d} notes, seqs {" ".join(map(str, seqn))}')
        print('      ' + describe(f, base))
        sys.stdout.flush()


def report_effects(banks, seqs):
    rom = Rom.open()
    _tracks, effects = aa_census.sound(rom)
    for e in sorted(effects):
        n = aa_census.VOICE_CLIPS.get(e, e)
        s = seqs.get(n)
        if s is None:
            print(f'effect 0x{e:02X}: no sequence')
            continue
        prog = {}
        played = []
        for ev in s.events:
            if ev.kind == 'prog':
                prog[ev.ch] = ev.a
            elif ev.kind == 'note':
                played.append((prog.get(ev.ch, 0), ev))
        print(f'effect 0x{e:02X} = {s.name} (seq {n}, bank {s.bank}): {len(played)} notes, '
              f'{s.seconds(s.length()):.1f} s')
        for p, ev in played[:4]:
            inst = banks.program(s.bank, p)
            r = inst.region_for(ev.a) if inst else None
            if r is None or r.type in (2, 3):
                print(f'      note {ev.a} vel {ev.b} gate {ev.gate} at {s.seconds(ev.t) * 1000:.0f} ms: '
                      f'{"psg/noise" if r else "unresolved"}')
                continue
            arc, idx = banks.wave_id(s.bank, r)
            w = banks.wave(arc, idx)
            f = features(decode(banks, arc, idx), w.rate)
            print(f'      note {ev.a} vel {ev.b} gate {ev.gate} at {s.seconds(ev.t) * 1000:.0f} ms '
                  f'on wave {arc}:{idx} ({aa_sbnk.CODINGS.get(w.coding, "?")} {w.rate} Hz'
                  f'{" loop" if w.loops else ""}, key {r.note}): ' + describe(f, r.note))
        sys.stdout.flush()


def write_wav(path, samples, rate):
    data = struct.pack('<%dh' % len(samples), *samples)
    hdr = b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVEfmt ' + struct.pack(
        '<IHHIIHH', 16, 1, 1, rate, rate * 2, 2, 16) + b'data' + struct.pack('<I', len(data))
    with open(path, 'wb') as f:
        f.write(hdr + data)


def main(argv):
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_wave: {e}', file=sys.stderr)
        return 1
    sdat = Sdat(rom.file('/sound_data.sdat'))
    banks = aa_sbnk.Banks(sdat)
    if argv[:1] == ['--features']:
        limit = int(argv[1]) if len(argv) > 1 else None
        report_features(banks, aa_seq.load_sequences(rom, sdat), limit)
        return 0
    if argv == ['--effects']:
        report_effects(banks, aa_seq.load_sequences(rom, sdat))
        return 0
    if len(argv) == 3 and argv[0] == '--wav':
        arc, idx = (int(x) for x in argv[1].split(':'))
        w = banks.wave(arc, idx)
        write_wav(argv[2], decode(banks, arc, idx), w.rate)
        print(f'wrote {argv[2]}: {w.rate} Hz')
        return 0
    print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

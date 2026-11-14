#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Does the game still fit the cartridge?

    python3 tools/aa_budget.py            # the table
    python3 tools/aa_budget.py --check    # the same; exit status 1 if over

The Loopy's cartridge window is 4,194,304 bytes and the whole game, cases
1-4, has to fit it.  Until the build packs real assets into a ROM, this
adds up what it can measure -- every asset the census names (tools/
aa_census.py), packed as raw DEFLATE the way the cartridge will store it --
and what it cannot yet, as reserves stated here in the open:

  code        the program, the platform layer, the sound library, the decoder.
              **Measured, not guessed, since 2026-09-22**: the built ELF's
              own sections, with a stated allowance on top and a tripwire
              under it (see CODE_RESERVE)
  audio       note data for the music cases 1-4 play, and the instrument and
              gesture maps (no samples: the Loopy's synth plays notes only)
  interface   the fixed interface pieces the general code reads by constant
              offset.  Set at 131,072 from an early measurement, and since
              accounted for almost exactly: 100,837 for the reads that go
              through the two copy routines, and 29,963 for the containers
              the touch-screen module names in the 732 KB gap at
              0x0251CA68 (the investigation's command plates, the
              episode-select titles).  130,800 of 131,072 -- so this
              reserve has no slack left in it.

A reserve is replaced by a measurement as soon as the thing exists.  The
ROM the build produces is checked too, when there is one.
"""
import os
import struct
import sys
import zlib

import aa_census
import aa_deflate
from aa_rom import Rom, RomError

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


# -- what the built ROM actually holds -------------------------------------

ELF = os.path.join('obj', 'LoopyAttorney.elf')
# The two blobs in .rodata that are counted elsewhere in this table: the
# asset pack is the pictures and pairs, and the packed script is the
# "script sections" line.
PACK_BIN = os.path.join('src', 'aa_gen', 'aa_pack.bin')


def elf_sections(path):
    """-> {name: size} from an ELF32's section headers.  Stdlib only.

    **The byte order comes from the file, not from the host.**  This one is
    big-endian, because the SH-1 is, and reading it the other way asks
    struct for a three-gigabyte buffer -- which is at least a loud failure
    rather than a plausible wrong number.
    """
    with open(path, 'rb') as fh:
        data = fh.read()
    if data[:4] != b'\x7fELF' or data[4] != 1:
        return None                     # not a 32-bit ELF
    end = '<' if data[5] == 1 else '>'
    e_shoff, = struct.unpack_from(end + 'I', data, 0x20)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(end + '3H', data, 0x2E)
    if not e_shoff or not e_shnum:
        return None

    def header(n):
        return struct.unpack_from(end + '10I', data, e_shoff + n * e_shentsize)

    if e_shoff + e_shnum * e_shentsize > len(data):
        return None                     # not the shape this expects
    str_off = header(e_shstrndx)[4]
    out = {}
    for n in range(e_shnum):
        h = header(n)
        stop = data.index(b'\0', str_off + h[0])
        out[data[str_off + h[0]:stop].decode('ascii', 'replace')] = h[5]
    return out


def elf_parts():
    """-> (program bytes, generated-table bytes), or None without a build.

    `program` is the code and the data it copies to RAM.  `tables` is
    .rodata less the two blobs this table already counts as assets -- the
    pack and the packed script -- so what is left is the aa_*_gen.h data
    the build bakes in.
    """
    path = os.path.join(REPO, ELF)
    if not os.path.exists(path):
        return None
    sec = elf_sections(path)
    if not sec:
        return None
    program = sum(sec.get(n, 0)
                  for n in ('.header', '.vectors', '.text', '.data', '.onchip',
                            '.ctors'))
    rodata = sec.get('.rodata', 0)
    pack = 0
    pack_path = os.path.join(REPO, PACK_BIN)
    if os.path.exists(pack_path):
        pack = os.path.getsize(pack_path)
    script = script_packed_bytes()
    tables = rodata - pack - script - audio_baked_bytes()
    if tables < 0:
        return None                     # the build and the generators differ
    return program, tables


AUDIO_GOLDEN = os.path.join(REPO, 'test', 'golden', 'audio_bake_sha1.txt')


def audio_baked_bytes():
    """The music and effect tables as the cartridge stores them, from the
    counts tools/aa_audio.py writes beside its golden hashes: an event is
    an lps_ev_t of 4 bytes, a song's record 12, the track index 32; an
    effect step is 4 bytes, a gesture 8, a program set 4, the effect
    index 128, the bank's record 16 and a big effect's row 6
    (platform/lps/lps_seq.h, lps_sfx.h). 0 before the first bake."""
    if not os.path.exists(AUDIO_GOLDEN):
        return 0
    events = songs = steps = gestures = progsets = bigs = 0
    with open(AUDIO_GOLDEN) as f:
        for line in f:
            w = line.split()
            if len(w) < 4:
                continue
            if w[1].startswith('song'):
                songs += 1
                events += int(w[2])
            elif w[1] == 'sfx_bank':
                gestures = int(w[2])
                if len(w) >= 7:
                    steps, progsets = int(w[4]), int(w[6])
                if len(w) >= 9:
                    bigs = int(w[8])
    return (events * 4 + songs * 12 + 32
            + steps * 4 + gestures * 8 + progsets * 4 + 128 + 16 + bigs * 6)


def blocks_as_built(struct):
    """The packed length of every block in one of the pack index's arrays.

    `struct` is the generated type -- AaPackItemBlock, AaPackChoiceBlock
    -- whose rows are (at, packed, raw).
    """
    path = os.path.join(REPO, 'src', 'aa_gen', 'aa_pack_gen.h')
    if not os.path.exists(path):
        return None
    total = 0
    inside = False
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            if line.startswith('static const ' + struct + ' '):
                inside = True
                continue
            if inside:
                if line.startswith('}'):
                    break
                bits = line.strip().strip('{},').split(',')
                if len(bits) >= 2:
                    try:
                        total += int(bits[1].strip().rstrip('u'))
                    except ValueError:
                        pass
    return total or None


def pieces_as_built():
    """The packed length of every fixed piece in the generated pack index."""
    path = os.path.join(REPO, 'src', 'aa_gen', 'aa_pack_gen.h')
    if not os.path.exists(path):
        return None
    total = 0
    seen = False
    with open(path, encoding='utf-8') as fh:
        lines = fh.readlines()
    for i, line in enumerate(lines):
        if line.startswith('#define AA_PACK_GAVEL_PACKED'):
            total += int(line.split()[2].rstrip('u'))
            seen = True
        if line.startswith('static const AaPackPicture aa_pack_overlay'):
            for row in lines[i + 1:]:
                if row.startswith('}'):
                    break
                bits = row.strip().strip('{},').split(',')
                if len(bits) >= 2:
                    try:
                        total += int(bits[1].strip().rstrip('u'))
                        seen = True
                    except ValueError:
                        pass
    return total if seen else None


def script_as_built():
    """What the generated script header holds: the packed chunks plus the
    tables it keeps unpacked.  None without a generated header, in which
    case the census's own figure stands."""
    path = os.path.join(REPO, 'src', 'aa_gen', 'aa_script_gen.h')
    if not os.path.exists(path):
        return None
    packed = script_packed_bytes()
    tables = 0
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            # `static const uint8_t aa_script_table_N[LEN] = {`
            if 'aa_script_table_' in line and '[' in line and '=' in line:
                try:
                    tables += int(line.split('[', 1)[1].split(']', 1)[0])
                except (ValueError, IndexError):
                    pass
    if not packed:
        return None
    return packed + tables


def script_packed_bytes():
    """How much of .rodata is the packed script, from its generated header."""
    path = os.path.join(REPO, 'src', 'aa_gen', 'aa_script_gen.h')
    if not os.path.exists(path):
        return 0
    total = 0
    with open(path, encoding='utf-8') as fh:
        for line in fh:
            # Each section's row is `{ at, packed, raw },`; the packed
            # length is the second number, and summing them is the blob.
            if line.lstrip().startswith('{') and line.count(',') >= 2:
                bits = line.strip().strip('{},').split(',')
                try:
                    total += int(bits[1].strip().rstrip('u'))
                except (ValueError, IndexError):
                    pass
    return total


CARTRIDGE = 4 * 1024 * 1024

# How far two deflate implementations disagree on this same census, which
# is the precision the figures below actually have.  Measured 2026-09-21:
# WSL's python3 (zlib 1.3) totals 4,414,165 and Windows' (zlib-ng 1.3.1)
# totals 4,413,103, from the same code, the same ROM and the same run.
# That is bigger than the margin decision D10 turns on -- 401 over one way
# against 661 inside the other -- so the sign of a margin this small is a
# fact about the compressor, not about the assets.
ZLIB_SPREAD = 1062

# Decision D10, signed off by the user on 2026-09-21.  All three measured
# reductions are **taken**, and each has its entry in DIFFERENCES.md:
#
#   thumbnails at 4 bits   the Move screen's thumbnails were the game's
#                          only 8-bit pictures.  aa_census re-quantises
#                          them to sixteen colours by median cut and packs
#                          them at 4 bits, counting the saving rather than
#                          remembering it, so it moves if the counting
#                          does.  Measured as implemented: 174,675 -> 49,675
#                          over the twenty-two thumbnails, a saving of
#                          125,000 -- more than the 106,967 the decision was
#                          taken on, because this also covers the three
#                          fixed ones and drops their palettes from 512
#                          bytes to 32.  The quality cost is in
#                          screenshots/m1-thumbnails-8bit-vs-4bit.png,
#                          rendered by the same code.
#   the GBA cartridge      pictures 0xDA and 0xDB, dropped from
#     screens              GENERAL_PICTURES.  sub_020685C8 looks for maker
#                          "08" and game code "ASBJ" in the second slot;
#                          the Loopy has no second slot, so the port could
#                          never show them.
#   audio re-baked         the reserve was 157,286 for note data and the
#                          instrument and gesture maps.  tools/aa_sseq.py
#                          --bake measures cases 1-4's 28 tracks and 56
#                          effects at 99,833, which is what is reserved
#                          now.
#
# **The maps are measured too, and listed separately below.**  They were
# M7's open number and came to 1,634 bytes: see tools/aa_sseq.py --maps.
# What is still open is not their size but their contents -- which preset
# stands for which program, and how each phrase goes -- which is authoring
# by ear, not counting.

# **The code reserve, re-based on a measurement (2026-09-22).**
#
# It was 262,144, set before any of the port existed.  This file's own rule
# is that "a reserve is replaced by a measurement as soon as the thing
# exists", and the program exists: `elf_parts()` below reads the built
# ELF's section headers and separates
#
#   program            .header + .vectors + .text + .data -- the code, and
#                      the initialised data it copies to RAM
#   generated tables   .rodata less the asset pack and the packed script,
#                      which is every aa_*_gen.h the build bakes in
#
# Measured on the SCENE=message build of 2026-09-22: **51,988 program and
# 47,311 tables, 99,299 together** -- against a reserve of 262,144.
#
# So the reserve becomes CODE_RESERVE below, which is the measurement plus
# a stated allowance for the milestones still to be written (the interface
# and status strip, the investigation, the audio driver, the save, the
# options screen).  **It is a budget with a tripwire, not a new guess**:
# `--check` fails if the measured total ever exceeds it, so it cannot be
# outgrown quietly the way a reserve nobody measures can.
#
# The allowance is deliberately generous -- it is 65% above what four
# milestones of port have cost so far, for five that are mostly interface
# code over machinery that already exists (the platform layer, the VM, the
# decoder and the sound library are all written and counted above).
#
# **Re-based again, 2026-09-22 (later), on the investigation.** The
# tripwire fired: the SCENE=message build with game state 4, the touch
# machine and the section walker's tables measured **91,252 program and
# 91,978 tables, 183,230 together** -- the tables nearly doubled, because
# the investigation is data (767 baked room actions, 453 hotspot records,
# 69 piece rows, 129 talk records). 224 KB leaves 46 KB for the audio
# driver's maps, the save, the title and the options screen, which are
# small code over tables already counted; the cartridge still has 150 KB
# to spare after it.
#
# **Re-based again (2026-09-24)**: the game loop, the item icon window
# and the interface sprites' art (18 KB of tiles and palettes in
# src/aa_gen/aa_iface_gen.h, which the port draws the testimony marker,
# the arrows, the confetti and the script's sprites from) took the 224 KB
# to 98 %. 256 KB leaves room for the audio driver's maps, the save, the
# title and the options; the cartridge still has 130 KB to spare after
# it.
#
# **And again (2026-09-24, later)**: the courtroom slide strip's code and
# the generated slide tables took 256 KB to 99 %%. 288 KB, with the
# cartridge at 3,848 KB of 4,096 after the strip's 62 KB went in raw.
#
# **And again (2026-09-27)**: three pictures drawn straight from the
# cartridge went into .rodata raw -- the Continue screen's LOAD panel
# (8.5 KB, tools/aa_conti_gen.py) and the Move screen's three frames of
# static (18 KB, tools/aa_static_gen.py), unpacked because the RAM has no
# room to unpack them into -- and took 288 KB to 103 %. 320 KB, with the
# cartridge at 3,912 KB of 4,096 after them. (The census's "move screen"
# class still counts the static's three frames packed, so they are
# counted twice here, by about 10 KB, on the safe side.)
#
# **And again (2026-10-06)**: the console pass's fixes (the strip reading
# the penalty marks' OAM entries, the verdict's put-back, the load frame's
# sweep, the select's scroll) took 320 KB to 99.9 %, 294 bytes spare.
# 328 KB: the cartridge has 49,152 spare, so 8 KB of it is moved to the
# code's line, and the window's spare reads 40 KB.
#
# **And again (2026-10-26)**: the routine-by-routine audit's fixes (the
# title's whole reset, the progress byte's index, the verdict's palettes,
# Examine's cursor, the pan arrows, the evidence examine's mark) took
# 328 KB to 99.8 %, 584 bytes spare, with more of them to come. 336 KB:
# the cartridge had 69,632 spare, and 8 KB of it moves to the code's line.
#
# **And again (2026-11-01)**: stickers (the BIOS print and its recovery),
# the mouse's plates, taps and per-field arrow took 336 KB to 99.9 %, 444
# bytes spare. 344 KB: the cartridge has 61,440 spare, and 8 KB of it
# moves to the code's line.
CODE_RESERVE = 352256           # 344 KB

# **The audio, baked (2026-09-24).** The two estimates that stood here --
# 99,833 of note data at 4 bytes a note and 1,634 of maps -- are replaced
# by the tables tools/aa_audio.py bakes, sized from the counts beside its
# golden hashes (audio_baked_bytes): 28 songs as lps_ev_t streams (an on
# and an off a note, so about 8 bytes a note, twice the estimate's) and
# 55 effect gestures. 222,868 at the first bake, 65,401 over the reserve
# D10 left; the cartridge as built is 4,161,536, 32,768 under the window.
# Whether that stands, or the music is thinned to make room for Phase
# E's screens, is decision D22.
# **The interface reserve gives way to the ROM as built (2026-09-24).**
# 131,072 stood here for the interface art still to be drawn; the pack
# now carries the interface sprites' blocks (27,584), the slide strip
# (62,240), the closing card, the icon box and the record's furniture,
# and the ROM as built is the truth about all of it. So the table below
# ends with the built ROM's own remainder -- what the build holds that
# no class above names -- and its total is the ROM's size. What the
# window still leaves is printed under it: that, not a reserve, is the
# room Phase E's screens have.
RESERVES = (
    ('code (reserve, re-based; see above)', CODE_RESERVE),
)


def deflate(data):
    """What the build's packer makes of it (tools/aa_deflate.py)."""
    return len(aa_deflate.deflate(data))


def main(argv):
    if argv not in ([], ['--check']):
        print('usage: aa_budget.py [--check]', file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
    except RomError as e:
        print(f'aa_budget: {e}', file=sys.stderr)
        return 1
    classes = aa_census.classes(rom)
    aa_deflate.prefill(b for _name, blobs, _ds in classes for b in blobs)
    rows = [(name, sum(deflate(b) for b in blobs))
            for name, blobs, _ds in classes]
    # **The script as the cartridge really stores it.**  The census
    # deflates whole sections, which is what the port used to carry; it
    # carries chunks now, with the tables unpacked, and that costs about
    # 61 KB more (tools/aa_script_gen.py has the measurement that chose
    # the chunk size).  Counting the model instead of the build would hide
    # the whole trade this budget was re-based to pay for.
    chunked = script_as_built()
    if chunked:
        rows = [(n, chunked if n == 'script sections' else v) for n, v in rows]
    # **The fixed pieces**, which no class of the census names: the game
    # loads them by address, not through any table, so they were never
    # counted and they are real weight. The gavel's burst and opcode 46's
    # two overlays, as the pack stores them (tools/aa_pack_gen.py).
    pieces = pieces_as_built()
    if pieces:
        rows.append(('fixed pieces (gavel, overlays)', pieces))
    # **The items as the cartridge stores them**, not as the census
    # models them. The port bakes each block flat (smaller: -12,402 over
    # the set) and shares the ones several items have in common (243
    # distinct blocks for 97 items), so the figure moves both ways and
    # only the built header knows where it lands.
    items = blocks_as_built('AaPackItemBlock')
    if items:
        rows = [(n, items if n == 'court-record graphics' else v)
                for n, v in rows]
    # **And the choice screen's answers the same way** (D13). The port
    # stores the pixels only -- one shared palette for all 284 and one
    # shared shape, both measured -- where the census counted the DS's
    # own entries, so again only the built header knows the figure.
    answers = blocks_as_built('AaPackChoiceBlock')
    if answers:
        rows = [(n, answers if n == 'choice buttons' else v)
                for n, v in rows]
    rows += list(RESERVES)
    rows.append(('audio (baked tables, measured)', audio_baked_bytes()))
    built = os.path.join(REPO, 'LoopyAttorney.bin')
    size = os.path.getsize(built) if os.path.exists(built) else 0
    named = sum(v for _, v in rows)
    if size:
        rows.append(('the rest of the ROM as built (interface art, strip, card, padding)',
                     size - named))
    total = sum(v for _, v in rows)
    for name, v in rows:
        print(f'  {name:30s}{v:10d}')
    print(f'  {"total":30s}{total:10d}  ({100.0 * total / CARTRIDGE:.1f}% of '
          f'{CARTRIDGE}; {CARTRIDGE - total:+d} to spare)')
    print(f'  {"":30s}{"":10s}  packed by {aa_deflate.packer()}')
    over = total > CARTRIDGE

    margin = CARTRIDGE - total
    print(f'\n  decision D10 is signed off and all three reductions are '
          f'taken above')
    print(f'  (DIFFERENCES.md): the thumbnails at 4 bits, the GBA cartridge '
          f'screens')
    print(f'  dropped, and the audio reserve down to the measured note '
          f'data.')
    print(f'  The instrument and gesture maps are counted too '
          f'(aa_sseq.py --maps).')
    print(f'  What is open is their contents, not their size: which preset '
          f'stands for')
    print(f'  which program, and how each phrase goes, are authoring by '
          f'ear.')
    if abs(margin) < ZLIB_SPREAD:
        print(f'\n  And {abs(margin)} is smaller than the difference '
              f'between two deflates')
        print(f'  ({ZLIB_SPREAD} bytes between zlib 1.3 and zlib-ng 1.3.1 on '
              f'this same census),')
        print(f"  so at this margin only the build's own packer settles the "
              f'sign.')

    if size:
        print(f'  the ROM as built: {size} bytes; the window leaves {CARTRIDGE - size} '
              f'for what is still to come (Phase E: D22)')
        over = over or size > CARTRIDGE

    # And what the code reserve is actually holding, which is the whole
    # point of re-basing it: a reserve nobody measures is a guess that
    # never changes, and this one was 2.6x the truth for four milestones.
    parts = elf_parts()
    if parts:
        program, tables = parts
        used = program + tables
        print(f'\n  the code reserve, measured from the built ELF:')
        print(f'    program (.header .vectors .text .data .onchip)  {program:d}')
        print(f'    generated tables (.rodata less the pack'
              f' and script){tables:8d}')
        print(f'    {"used of the reserve":38s}{used:10d}'
              f'  ({100.0 * used / CODE_RESERVE:.1f}% of {CODE_RESERVE};'
              f' {CODE_RESERVE - used:+d} to spare)')
        if used > CODE_RESERVE:
            print('aa_budget: the code has outgrown its reserve; re-base it '
                  'again, deliberately', file=sys.stderr)
            over = True
    else:
        print('\n  (no built ELF, so the code reserve is not checked)')

    if over:
        print('aa_budget: OVER the cartridge', file=sys.stderr)
    return 1 if over and argv == ['--check'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

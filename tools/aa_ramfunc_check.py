#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check that the hot code runs from work RAM.

    python3 tools/aa_ramfunc_check.py [--check]

The cartridge's ROM is slow to fetch from, so the pixel loops and the
decoders are marked `LP_RAMFUNC` or `LP_RAMLEAF` (platform/lp_platform.h),
and tools/loopy.ld puts libgcc's variable-shift helpers in RAM too: on the
SH-1 every `x >> n` is a call into one of them. A routine that loses its
mark, or a linker-script edit that drops the helpers back into ROM,
costs frame time without failing anything else, so this reads the built
ELF's symbol table and says so.

  * every routine the sources mark `LP_RAMFUNC` or `LP_RAMLEAF` is at a
    work-RAM address (0x09000000..0x0907FFFF), or is absent because it was inlined -- and
    then every call to it sits inside a routine that is itself marked;
  * every routine marked `LP_ONCHIP` is in the CPU's on-chip RAM
    (0x0F000000..0x0F0003EF);
  * the shift and multiply helpers (`___ashlsi3`, `___ashrsi3`,
    `___lshrsi3`, `___mulsi3`), where linked, are in work RAM.

Reads obj/LoopyAttorney.elf (scripts/build.sh); skipped when there is none.
Standard library only.
"""
import glob
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
ELF = os.path.join(REPO, 'obj', 'LoopyAttorney.elf')
RAM_LO, RAM_HI = 0x09000000, 0x09080000
ONCHIP_LO, ONCHIP_HI = 0x0F000000, 0x0F0003F0
HELPERS = ('___ashlsi3', '___ashrsi3', '___lshrsi3', '___mulsi3')

MARKED = re.compile(r'LP_RAM(?:FUNC|LEAF)\b[^;{()]*?\b([A-Za-z_]\w*)\s*\(')
ONCHIP = re.compile(r'LP_ONCHIP\b[^;{()]*?\b([A-Za-z_]\w*)\s*\(')
HEADER = re.compile(r'^[A-Za-z_][^;]*\b([A-Za-z_]\w*)\s*\(')


def symbols(path):
    """-> {name: address} for the ELF's functions (32-bit, either endian)."""
    data = open(path, 'rb').read()
    if data[:4] != b'\x7fELF' or data[4] != 1:
        raise ValueError(f'{path}: not a 32-bit ELF')
    e = '<' if data[5] == 1 else '>'
    shoff, = struct.unpack_from(e + 'I', data, 0x20)
    shentsize, shnum = struct.unpack_from(e + 'HH', data, 0x2E)
    sections = [struct.unpack_from(e + 'IIIIIIIIII', data, shoff + i * shentsize)
                for i in range(shnum)]
    out = {}
    for sh in sections:
        if sh[1] != 2:                  # SHT_SYMTAB
            continue
        strtab = sections[sh[6]]
        for k in range(sh[5] // 16):
            name, value, _size, info, _o, _shndx = struct.unpack_from(
                e + 'IIIBBH', data, sh[4] + 16 * k)
            if info & 0xF != 2:         # STT_FUNC
                continue
            at = strtab[4] + name
            out[data[at:data.index(b'\0', at)].decode('ascii')] = value
    return out


def marked_routines():
    """-> ({name: file}, {file: [(line, text)]}, {on-chip name: file}) from
    the sources."""
    names, texts, onchip = {}, {}, {}
    for path in sorted(glob.glob(os.path.join(REPO, 'platform', '*.c'))
                       + glob.glob(os.path.join(REPO, 'src', '*.c'))):
        text = open(path, encoding='utf-8').read()
        texts[path] = text.split('\n')
        for m in MARKED.finditer(text):
            names.setdefault(m.group(1), path)
        for m in ONCHIP.finditer(text):
            onchip.setdefault(m.group(1), path)
    return names, texts, onchip


def callers_marked(name, texts):
    """-> [(file, line, enclosing header)] for calls outside a marked routine."""
    bad = []
    call = re.compile(r'\b' + re.escape(name) + r'\s*\(')
    for path, lines in texts.items():
        header = ''
        for n, ln in enumerate(lines, 1):
            if HEADER.match(ln) and not ln.rstrip().endswith(';'):
                header = ln
            if call.search(ln) and not HEADER.match(ln):
                if 'LP_RAMFUNC' not in header and 'LP_RAMLEAF' not in header:
                    bad.append((os.path.relpath(path, REPO), n, header.strip()))
    return bad


def main(argv):
    if argv not in ([], ['--check']):
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    if not os.path.exists(ELF):
        print('aa_ramfunc_check: no obj/LoopyAttorney.elf (scripts/build.sh); skipped')
        return 0
    syms = symbols(ELF)
    names, texts, onchip = marked_routines()
    problems, in_ram, inlined, on_chip = [], 0, 0, 0
    for name, path in sorted(onchip.items()):
        # noinline, so it is there unless nothing calls it.
        found = [(s, at) for s, at in syms.items()
                 if s in ('_' + name, name) or s.startswith('_' + name + '.')]
        for s, at in found:
            if ONCHIP_LO <= at < ONCHIP_HI:
                on_chip += 1
            else:
                problems.append(f'{name} ({os.path.relpath(path, REPO)}) as {s} '
                                f'at {at:#010x}, not in on-chip RAM')
    for name, path in sorted(names.items()):
        # The routine itself, or GCC's specialised copies of it
        # (`_Widen.constprop.0`, `.isra.0`, `.part.0`), which keep its
        # section.
        found = [(s, at) for s, at in syms.items()
                 if s in ('_' + name, name) or s.startswith('_' + name + '.')]
        if found:
            outside = [(s, at) for s, at in found if not RAM_LO <= at < RAM_HI]
            if outside:
                for s, at in outside:
                    problems.append(f'{name} ({os.path.relpath(path, REPO)}) as {s} '
                                    f'at {at:#010x}, not in work RAM')
            else:
                in_ram += 1
            continue
        inlined += 1
        for where in callers_marked(name, texts):
            problems.append(f'{name} is inlined, and called at {where[0]}:{where[1]} '
                            f'outside a marked routine ({where[2][:60]})')
    helpers = 0
    for h in HELPERS:
        at = syms.get(h)
        if at is None:
            continue
        helpers += 1
        if not RAM_LO <= at < RAM_HI:
            problems.append(f'{h} at {at:#010x}, not in work RAM (tools/loopy.ld)')
    for p in problems:
        print(f'aa_ramfunc_check: {p}')
    print(f'aa_ramfunc_check: {in_ram} marked routines in work RAM, {inlined} inlined into '
          f'marked ones, {on_chip} on-chip, {helpers} libgcc helpers in work RAM'
          + (f'; {len(problems)} problem(s)' if problems else ''))
    return 1 if problems and argv == ['--check'] else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

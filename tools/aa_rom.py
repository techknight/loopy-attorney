#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""The one way into the user's ROM image.

Every tool that reads anything from the game imports this module; nothing
else opens the ROM.  The image is identified by its SHA-1 -- filenames are
irrelevant -- and refused, naming what was found and what was expected, if
it is not the known one.  It may be a .nds of any name (in any case), or a
.nds inside a .zip, and may be trimmed: a trimmed dump is padded back to
full size before the SHA-1 is taken (untrim()).

    from aa_rom import Rom
    rom = Rom.open()                 # ATTORNEY_ROM_DIR, default ../resources
    data = rom.file('/mes_all.bin')
    arm9 = rom.arm9()                # the static segment, as loaded
    for seg in rom.autoload(): ...   # (address, bytes, bss_size)

    python3 tools/aa_rom.py --info
    python3 tools/aa_rom.py --list
    python3 tools/aa_rom.py --extract build/nds [PATH ...]
    python3 tools/aa_rom.py --compare OTHER.nds

With more than one known image in the directory the first one listed in
KNOWN wins; set ATTORNEY_ROM_SHA1 to pick another.

--extract with no paths writes the program segments only (arm9.bin,
arm9_itcm.bin, arm9_dtcm.bin, arm7.bin, for the disassembler); with paths,
those files from the ROM's file system.  Everything it writes is the
game's and belongs under build/, which is never committed.

Format: a Nintendo DS cartridge image.  The header gives the ARM9 and ARM7
program segments and the file system's two tables: the FAT (a start and end
offset per file ID) and the FNT (directories of names, which assign the
IDs).  The ARM9 segment carries a table of "autoload" blocks that its
startup code copies elsewhere (here: into ITCM and DTCM); the table is found
through the module parameters, whose offset follows the segment in the ROM.
"""
import hashlib
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)

# The images this port can be built from, best first: with more than one in
# the directory the first of these wins, so that adding an image can never
# quietly change what a build reads. ATTORNEY_ROM_SHA1 forces one.
#
# Both carry the same data -- 14 of their 15 files are byte-identical and
# cases 1-4's English script matches to the byte -- but their ARM9 addresses
# differ, so every table is looked up per image (tools/aa_facts.py).
KNOWN = {
    '0631d0cd418ac4f1cbc387a85303c8ad8b104d58':
        'Phoenix Wright - Ace Attorney (USA), game code AGYE',
    '056070f41424f4a7f1613edcc97f4118db01c186':
        'Gyakuten Saiban - Yomigaeru Gyakuten (Japan) (En,Ja), game code AGYJ',
}

# What follows the ARM9 segment in the ROM: this word, then the offset of
# the module parameters within the segment.
NITROCODE = 0xDEC00621


class RomError(Exception):
    """A problem with the ROM image; the message says exactly what."""


# Archives the build cannot open with the standard library: named in the
# refusal, so that a dump left packed is not simply "not found".
UNREAD_ARCHIVES = ('.7z', '.rar', '.gz', '.xz', '.bz2', '.tar')


def find_dir():
    d = os.environ.get('ATTORNEY_ROM_DIR')
    if not d:
        d = os.path.join(REPO, '..', 'resources')
    return os.path.abspath(d)


def untrim(data):
    """The image as a full-size dump has it.  Many .nds files are trimmed:
    cut short after the bytes the header says the game uses (0x80), or
    padded out again some other way.  On the full-size cartridge image
    everything past that point is 0xFF up to the capacity the header gives
    (0x14), so a trimmed dump is put back exactly by padding its used part
    with 0xFF, and the SHA-1 below still checks the whole thing.  Anything
    that does not look like a DS header is returned as it is."""
    if len(data) < 0x200 or data[0x14] > 15:
        return data
    used = struct.unpack_from('<I', data, 0x80)[0]
    full = (128 * 1024) << data[0x14]
    if not 0x4000 <= used <= full or used > len(data) or len(data) > full:
        return data
    if len(data) == full and data[used:].count(0xFF) == full - used:
        return data
    return data[:used] + b'\xff' * (full - used)


def read_file(path):
    with open(path, 'rb') as fh:
        return fh.read()


def candidates(dirpath):
    """-> [(label, read)] for every DS image in dirpath: .nds files whatever
    the case of the name, and .nds files inside .zip archives; read() gives
    the bytes.  Also -> [names of archives the build cannot open]."""
    import zipfile
    found, unread = [], []
    for name in sorted(os.listdir(dirpath)):
        path = os.path.join(dirpath, name)
        if not os.path.isfile(path):
            continue
        low = name.lower()
        if low.endswith('.nds'):
            found.append((name, lambda p=path: read_file(p)))
        elif low.endswith('.zip'):
            try:
                with zipfile.ZipFile(path) as z:
                    members = [m for m in z.namelist()
                               if m.lower().endswith('.nds')]
            except (zipfile.BadZipFile, OSError):
                unread.append(name)
                continue
            for m in members:
                def read(p=path, m=m):
                    with zipfile.ZipFile(p) as z:
                        return z.read(m)
                found.append((f'{name}:{m}', read))
        elif low.endswith(UNREAD_ARCHIVES):
            unread.append(name)
    return found, unread


def find_image(dirpath):
    """-> (label, sha1, bytes) of the known image in dirpath, whatever it is
    called, trimmed or not, loose or in a .zip."""
    if not os.path.isdir(dirpath):
        raise RomError(
            f'{dirpath} is not a directory\n'
            f'  Put your dump of Phoenix Wright - Ace Attorney (USA) for the\n'
            f'  Nintendo DS (or of the Japanese release, which carries the same\n'
            f'  English script) in ../resources beside the repository, or point\n'
            f'  ATTORNEY_ROM_DIR at the directory that holds it.')
    want = os.environ.get('ATTORNEY_ROM_SHA1', '').strip().lower()
    images, unread = candidates(dirpath)
    found, known = [], {}
    for label, read in images:
        try:
            raw = read()
        except (OSError, RuntimeError, ValueError) as e:
            found.append((label, f'could not be read ({e})'))
            continue
        data = untrim(raw)
        digest = hashlib.sha1(data).hexdigest()
        if digest in KNOWN:
            if digest not in known:
                if len(data) != len(raw):
                    label += f' (trimmed to {len(raw)} bytes; restored)'
                known[digest] = (label, digest, data)
        else:
            found.append((label, describe_unknown(raw, digest)))
    if want:
        if want in known:
            return known[want]
        if want in KNOWN:
            raise RomError(f'ATTORNEY_ROM_SHA1 asks for {want}\n'
                           f'  ({KNOWN[want]})\n'
                           f'  but no image in {dirpath} has that hash')
        raise RomError(f'ATTORNEY_ROM_SHA1={want} is not an image this port '
                       f'knows')
    for digest in KNOWN:                    # best first
        if digest in known:
            return known[digest]
    lines = [f'no known ROM image in {dirpath}', '  expected one of:']
    lines += [f'    {d}  {name}' for d, name in KNOWN.items()]
    lines.append('  found:' if found else
                 '  found: no .nds files (nor .nds files in a .zip)')
    lines += [f'    {name}: {what}' for name, what in found]
    if unread:
        lines.append('  archives the build cannot open (extract the .nds '
                     'from them first):')
        lines += [f'    {name}' for name in unread]
    raise RomError('\n'.join(lines))


def describe_unknown(data, digest):
    """What an image the port does not know seems to be, for the refusal."""
    code = data[0x0C:0x10] if len(data) >= 0x10 else b''
    if code in (b'AGYE', b'AGYJ'):
        return (f'sha1 {digest}: this game ({code.decode()}), but not a clean '
                f'dump of it -- a patched, translated or bad copy?')
    return f'sha1 {digest}: not this game'


class Rom:
    def __init__(self, path, digest, data):
        self.path = path
        self.sha1 = digest
        self.data = data
        self._parse_header()
        self._parse_files()

    @classmethod
    def open(cls, dirpath=None):
        return cls(*find_image(dirpath or find_dir()))

    # -- header ----------------------------------------------------------

    def _u32(self, off):
        return struct.unpack_from('<I', self.data, off)[0]

    def _parse_header(self):
        d = self.data
        self.title = d[0x00:0x0C].rstrip(b'\0').decode('ascii')
        self.code = d[0x0C:0x10].decode('ascii')
        self.maker = d[0x10:0x12].decode('ascii')
        (self.arm9_off, self.arm9_entry, self.arm9_base,
         self.arm9_size) = struct.unpack_from('<4I', d, 0x20)
        (self.arm7_off, self.arm7_entry, self.arm7_base,
         self.arm7_size) = struct.unpack_from('<4I', d, 0x30)
        self.fnt_off, self.fnt_size = struct.unpack_from('<2I', d, 0x40)
        self.fat_off, self.fat_size = struct.unpack_from('<2I', d, 0x48)
        self.ovl9_off, self.ovl9_size = struct.unpack_from('<2I', d, 0x50)
        self.ovl7_off, self.ovl7_size = struct.unpack_from('<2I', d, 0x58)
        if self.ovl9_size or self.ovl7_size:
            raise RomError('the image has overlays; this one should not')

    # -- file system -----------------------------------------------------

    def _parse_files(self):
        n = self.fat_size // 8
        self.fat = [struct.unpack_from('<2I', self.data, self.fat_off + 8 * i)
                    for i in range(n)]
        self.files = {}      # '/dir/name' -> file ID
        self._walk(0xF000, '')
        for path, fid in self.files.items():
            if fid >= n:
                raise RomError(f'{path}: file ID {fid} is outside the FAT')

    def _walk(self, dir_id, prefix):
        # A directory's main-table entry: the offset of its name list, the
        # ID of its first file, and (unused here) its parent.
        entry = self.fnt_off + 8 * (dir_id & 0x0FFF)
        sub_off, fid = struct.unpack_from('<IH', self.data, entry)
        p = self.fnt_off + sub_off
        while True:
            t = self.data[p]
            p += 1
            if t == 0:
                break
            length = t & 0x7F
            name = self.data[p:p + length].decode('ascii')
            p += length
            if t & 0x80:
                sub_id = struct.unpack_from('<H', self.data, p)[0]
                p += 2
                self._walk(sub_id, f'{prefix}/{name}')
            else:
                self.files[f'{prefix}/{name}'] = fid
                fid += 1

    def file_span(self, path):
        """-> (ROM offset, size) of a file.  The leading slash is optional:
        Git Bash rewrites an argument that begins with one into a Windows
        path before the tool ever sees it."""
        if not path.startswith('/'):
            path = '/' + path
        if path not in self.files:
            raise RomError(f'{path}: no such file in the ROM '
                           f'(--list shows what there is)')
        start, end = self.fat[self.files[path]]
        return start, end - start

    def file(self, path):
        start, size = self.file_span(path)
        return self.data[start:start + size]

    # -- program segments --------------------------------------------------

    def arm7(self):
        return self.data[self.arm7_off:self.arm7_off + self.arm7_size]

    def _arm9_raw(self):
        return self.data[self.arm9_off:self.arm9_off + self.arm9_size]

    def module_params(self):
        """The ARM9 module parameters, as a dict of addresses."""
        foot = self.arm9_off + self.arm9_size
        if self._u32(foot) != NITROCODE:
            raise RomError('no module-parameter footer after the ARM9 segment')
        mp = self.arm9_off + self._u32(foot + 4)
        names = ('autoload_list', 'autoload_list_end', 'autoload_start',
                 'bss_start', 'bss_end', 'compressed_end', 'sdk_version')
        vals = struct.unpack_from('<7I', self.data, mp)
        out = dict(zip(names, vals))
        out['offset'] = mp - self.arm9_off
        if out['compressed_end']:
            raise RomError('the ARM9 segment is compressed; this image\'s '
                           'should not be')
        return out

    def autoload(self):
        """-> [(address, bytes, bss_size)]: the blocks the ARM9's startup
        copies out of its own segment, in order."""
        mp = self.module_params()
        raw = self._arm9_raw()
        base = self.arm9_base
        src = mp['autoload_start'] - base
        out = []
        p = mp['autoload_list'] - base
        while p < mp['autoload_list_end'] - base:
            addr, size, bss = struct.unpack_from('<3I', raw, p)
            out.append((addr, raw[src:src + size], bss))
            src += size
            p += 12
        return out

    def arm9(self):
        """The ARM9's static segment: what stays at its load address once
        the autoload blocks have been copied away."""
        mp = self.module_params()
        return self._arm9_raw()[:mp['autoload_start'] - self.arm9_base]

    # -- reports -----------------------------------------------------------

    def info(self):
        mp = self.module_params()
        lines = [
            f'{self.path}',
            f'  {KNOWN[self.sha1]}',
            f'  sha1 {self.sha1}',
            f'  title {self.title!r} code {self.code} maker {self.maker} '
            f'size {len(self.data)}',
            f'  arm9  rom {self.arm9_off:#x} size {self.arm9_size:#x} '
            f'base {self.arm9_base:#010x} entry {self.arm9_entry:#010x}',
            f'  arm7  rom {self.arm7_off:#x} size {self.arm7_size:#x} '
            f'base {self.arm7_base:#010x} entry {self.arm7_entry:#010x}',
            f'  module params at arm9+{mp["offset"]:#x}: sdk '
            f'{mp["sdk_version"]:#010x}, static ends '
            f'{mp["autoload_start"]:#010x}, bss {mp["bss_start"]:#010x}..'
            f'{mp["bss_end"]:#010x}',
        ]
        for addr, blob, bss in self.autoload():
            lines.append(f'  autoload -> {addr:#010x} size {len(blob):#x} '
                         f'bss {bss:#x}')
        lines.append(f'  files {len(self.files)} (FAT entries {len(self.fat)})')
        return '\n'.join(lines)

    def listing(self):
        rows = sorted(self.files.items(), key=lambda kv: kv[1])
        return '\n'.join(
            f'{fid:3d}  {self.fat[fid][0]:#010x}  '
            f'{self.fat[fid][1] - self.fat[fid][0]:10d}  {path}'
            for path, fid in rows)


def extract(rom, outdir, paths):
    os.makedirs(outdir, exist_ok=True)
    todo = []
    if paths:
        for path in paths:
            name = path.strip('/').replace('/', '_')
            todo.append((name, rom.file(path)))
    else:
        todo.append(('arm9.bin', rom.arm9()))
        todo.append(('arm7.bin', rom.arm7()))
        for addr, blob, _bss in rom.autoload():
            todo.append((f'arm9_autoload_{addr:08x}.bin', blob))
    for name, blob in todo:
        with open(os.path.join(outdir, name), 'wb') as fh:
            fh.write(blob)
        print(f'{len(blob):10d}  {os.path.join(outdir, name)}')



# Tables the tools read from the ARM9 by address, for --compare. Each is
# (name, address in the USA ARM9, bytes); a second image is only usable
# once every one of them has been found in it.
COMPARE_TABLES = (
    ('picture table', 0x020A7A80, 243 * 16),
    ('picture variants', 0x020A6B68, 58 * 16),
    ('slot table', 0x020A8D4C, 704 * 4),
    ('animation records', 0x020A984C, 184 * 0x18),
    ('animation variants', 0x020A8AC4, 27 * 0x18),
    ('court-record items', 0x020AB048, 64 * 0x18),
    ('sprite shapes', 0x020A89B0, 16 * 4),
    ('font widths', 0x020B3D08, 0x110),
    ('game-over messages', 0x020AAB0C, 32 * 2),
    ('script sprite art', 0x020AAB9C, 32 * 0x10),
    ('slide profiles', 0x020AAFD8, 3 * 0x20),
    # Tables of addresses -- the opcode handlers (0x020B3F98), the game
    # states (0x020B3B2C), the touch states (0x020B48E0), the per-run state
    # functions (0x020B3C1C) -- are deliberately not here: every entry in
    # them is an address, so their bytes differ in any other build and they
    # have to be found by finding their routines instead.
)


def compare(other_path):
    """Print how a second image differs from the one this port is built
    from: which files, which script sections, and where the ARM9's tables
    moved to. Deciding whether to accept it is a judgement, not a test, so
    this reports and does not pass or fail."""
    with open(other_path, 'rb') as fh:
        data = fh.read()
    other = Rom(other_path, hashlib.sha1(data).hexdigest(), data)
    mine = Rom.open()
    for r, tag in ((mine, 'built from'), (other, 'compared   ')):
        print(f'{tag}: {r.title} {r.code} sha1 {r.sha1}')
        print(f'             {len(r.data)} bytes, arm9 {r.arm9_size}, '
              f'{len(r.files)} files')

    a, b = set(mine.files), set(other.files)
    if a - b or b - a:
        print(f'file names only in one: {sorted(a - b)} / {sorted(b - a)}')
    same = differ = 0
    for name in sorted(a & b):
        if mine.file(name) == other.file(name):
            same += 1
        else:
            differ += 1
            print(f'  {name} differs: {len(mine.file(name))} vs '
                  f'{len(other.file(name))} bytes')
    print(f'{same} files byte-identical, {differ} different')

    try:
        from aa_mes import Script
        mm, oo = Script(mine.file('/mes_all.bin')), Script(other.file('/mes_all.bin'))
        bad = [s for s in range(min(mm.sections, oo.sections))
               if mm.section(s) != oo.section(s)]
        print(f'script: {mm.sections} sections each; '
              f'{len(bad)} differ in their English half'
              + (f' ({", ".join(str(s) for s in bad)})' if bad else ''))
        cases = [s for s in bad if s <= 16]
        print('  cases 1-4 (sections 0-16): '
              + ('identical' if not cases else f'DIFFER in {cases}'))
    except RomError as e:
        print(f'script: {e}')

    mine9, other9 = mine.arm9(), other.arm9()
    print(f'ARM9: {len(mine9)} vs {len(other9)} bytes '
          f'({len(other9) - len(mine9):+d})')
    for name, addr, size in COMPARE_TABLES:
        want = mine9[addr - mine.arm9_base:addr - mine.arm9_base + size]
        hits = []
        start = 0
        while True:
            i = other9.find(want, start)
            if i < 0:
                break
            hits.append(i + other.arm9_base)
            start = i + 1
        if not hits:
            print(f'  {name:22s} {addr:#010x} -> not found')
        else:
            where = ' '.join(f'{h:#010x}' for h in hits[:3])
            print(f'  {name:22s} {addr:#010x} -> {where} '
                  f'({hits[0] - addr:+d})'
                  + ('' if len(hits) == 1 else f' [{len(hits)} matches]'))
    return 0

def main(argv):
    if argv[:1] == ['--compare'] and len(argv) == 2:
        try:
            return compare(argv[1])
        except (RomError, OSError) as e:
            print(f'aa_rom: {e}', file=sys.stderr)
            return 1
    if not argv or argv[0] not in ('--info', '--list', '--extract'):
        print(__doc__.strip().split('\n\n')[2], file=sys.stderr)
        return 2
    try:
        rom = Rom.open()
        if argv[0] == '--info':
            print(rom.info())
        elif argv[0] == '--list':
            print(rom.listing())
        else:
            if len(argv) < 2:
                raise RomError('--extract needs an output directory')
            extract(rom, argv[1], argv[2:])
    except RomError as e:
        print(f'aa_rom: {e}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

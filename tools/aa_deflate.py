#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Raw DEFLATE for the cartridge, the one packer every tool uses.

    python3 tools/aa_deflate.py            # which packer, and its cache

**zopfli when it is there, zlib -9 when it is not.** zopfli (Google's
exhaustive DEFLATE encoder) writes ordinary DEFLATE streams -- the port's
decoder (src/aa_inflate.c) reads them as it reads zlib's -- about 6 %
smaller on this game's data: 209 KB across the pack and the script when
it was measured (2026-09-26), room the 4 MB cartridge did not have.
It is not part of the repository and not a Python module: scripts/
setup-toolchain.sh builds it into ~/tools/zopfli, ATTORNEY_ZOPFLI names
another copy. Without it the tools still run, bigger, but the game no
longer fits the cartridge (by some 160 KB, 2026-11-14), so scripts/
build.sh refuses to start without it.

zopfli is slow -- five CPU-minutes over the whole game at 15 iterations
-- so every result is kept in ~/.cache/loopy-attorney-deflate under the
hash of the zopfli binary, the iterations and the input, and prefill()
packs a batch on every core. Each stream is inflated back and compared
before it is kept.
"""
import concurrent.futures
import hashlib
import os
import subprocess
import sys
import tempfile
import zlib

ITERATIONS = 15
CACHE = os.path.join(os.path.expanduser('~'), '.cache', 'loopy-attorney-deflate')


def _find():
    path = os.environ.get('ATTORNEY_ZOPFLI') or os.path.join(
        os.path.expanduser('~'), 'tools', 'zopfli', 'zopfli')
    return path if os.path.isfile(path) and os.access(path, os.X_OK) else None


ZOPFLI = _find()
_salt = None


def packer():
    """-> a one-line name for the packer in use."""
    if ZOPFLI:
        return f'zopfli --i{ITERATIONS} ({ZOPFLI})'
    return f'zlib {zlib.ZLIB_RUNTIME_VERSION} -9 (no zopfli found)'


def _zlib(data):
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    return c.compress(data) + c.flush()


def _key(data):
    global _salt
    if _salt is None:
        with open(ZOPFLI, 'rb') as fh:
            _salt = hashlib.sha1(fh.read()).hexdigest() + f':i{ITERATIONS}:'
    return hashlib.sha1(_salt.encode() + data).hexdigest()


def _path(key):
    return os.path.join(CACHE, key[:2], key)


def _zopfli(data, key):
    with tempfile.NamedTemporaryFile(delete=False) as fh:
        fh.write(data)
        src = fh.name
    try:
        out = subprocess.run([ZOPFLI, f'--i{ITERATIONS}', '--deflate', '-c', src],
                             capture_output=True, check=True).stdout
    finally:
        os.unlink(src)
    if zlib.decompress(out, -15) != data:
        raise RuntimeError('zopfli wrote a stream that does not inflate back')
    # The shorter of the two: on a few tiny inputs zlib's is.
    z = _zlib(data)
    if len(z) < len(out):
        out = z
    path = _path(key)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + f'.{os.getpid()}.tmp'
    with open(tmp, 'wb') as fh:
        fh.write(out)
    os.replace(tmp, path)
    return out


def deflate(data):
    """-> the raw DEFLATE stream of `data`."""
    data = bytes(data)
    if not ZOPFLI or not data:
        return _zlib(data)
    key = _key(data)
    try:
        with open(_path(key), 'rb') as fh:
            return fh.read()
    except OSError:
        return _zopfli(data, key)


def prefill(blobs):
    """Pack every blob not yet in the cache, on every core."""
    if not ZOPFLI:
        return
    todo, seen = [], set()
    for b in blobs:
        b = bytes(b)
        if not b:
            continue
        key = _key(b)
        if key not in seen and not os.path.exists(_path(key)):
            seen.add(key)
            todo.append((b, key))
    if not todo:
        return
    print(f'aa_deflate: packing {len(todo)} new blobs with zopfli', file=sys.stderr)
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        list(ex.map(lambda t: _zopfli(*t), todo))


if __name__ == '__main__':
    print(packer())
    print(f'cache: {CACHE}')

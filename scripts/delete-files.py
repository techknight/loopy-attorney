#!/usr/bin/env python3
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Delete exactly the files named, one by one, and nothing else.

    python scripts/delete-files.py FILE [FILE ...]

Each argument must be the full name of one existing file: a wildcard, a
directory, or a name that is not there is refused and reported, and the
others still go. Prints each file it deleted. For the emulator's
leftover saves (a capture ROM's .sav beside it) and the like, in place
of a shell `rm` with a pattern.
"""
import os
import sys


def main(argv):
    if not argv:
        print(__doc__.strip().split('\n\n')[1], file=sys.stderr)
        return 2
    bad = 0
    for name in argv:
        if any(ch in name for ch in '*?['):
            print(f'refused (wildcard): {name}', file=sys.stderr)
            bad = 1
        elif os.path.isdir(name):
            print(f'refused (a directory): {name}', file=sys.stderr)
            bad = 1
        elif not os.path.isfile(name):
            print(f'not there: {name}')
        else:
            os.remove(name)
            print(f'deleted: {name}')
    return bad


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

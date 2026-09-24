#!/bin/bash
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Build the ROM.
#
# Locates the Wonderful Toolchain in either of the two places it normally
# lives, then builds. When the source tree is on a Windows drive (/mnt/...),
# the build runs against a WSL-native copy instead: drvfs is slow enough
# that copying the tree twice is still faster than compiling on it.
#
# Usage: scripts/build.sh [make args...]
#
set -e

for d in /opt/wonderful "$HOME/wonderful"; do
    if [ -x "$d/toolchain/gcc-sh-elf/bin/sh-elf-gcc" ]; then
        WF="$d"
        break
    fi
done

if [ -z "$WF" ]; then
    echo "Wonderful Toolchain not found in /opt/wonderful or \$HOME/wonderful." >&2
    echo "Run scripts/setup-toolchain.sh first." >&2
    exit 1
fi

SRC="$(cd "$(dirname "$0")/.." && pwd)"

# GNU make 4.3+ (grouped targets); on macOS that is Homebrew's gmake.
MAKE="$(command -v gmake || command -v make)"

# The ROM image's directory, made absolute so the extractor finds it from
# the WSL-native work copy too (a fresh flag sentinel there makes make run
# the extraction again, and it keeps one rule for both trees).
ROMDIR="${ATTORNEY_ROM_DIR:-$SRC/../resources}"
if [ -d "$ROMDIR" ]; then
    ROMDIR="$(realpath "$ROMDIR")"
fi
export ATTORNEY_ROM_DIR="$ROMDIR"

# Extract the ROM's assets first, here in the source tree. The make args go
# to this step too, so a switch that changes extraction is not silently
# ignored.
"$MAKE" -C "$SRC" gen "$@"

case "$SRC" in
    /mnt/*)
        WORK="$HOME/.cache/loopy-attorney-build"
        mkdir -p "$WORK"
        # --delete, so a source removed from the tree goes from the copy
        # too and the link no longer picks it up (a renamed file once
        # linked twice, and a deleted one went on being linked). The
        # excluded directories are not touched by it: obj/ stays, and
        # with it the incremental build; the objects of removed sources
        # left in obj/ are not in the makefile's list and are not linked.
        rsync -a --delete --exclude obj/ --exclude build/ --exclude '.git/' \
              "$SRC/" "$WORK/"
        "$MAKE" -C "$WORK" WONDERFUL_TOOLCHAIN="$WF" "$@"
        for f in LoopyAttorney.bin LoopyAttorney-byteswapped.bin LoopyAttorney.elf; do
            [ -f "$WORK/$f" ] && cp "$WORK/$f" "$SRC/$f"
        done
        ;;
    *)
        "$MAKE" -C "$SRC" WONDERFUL_TOOLCHAIN="$WF" "$@"
        ;;
esac

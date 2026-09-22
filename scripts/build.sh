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
        # Deliberately not --delete: obj/ lives here and is what makes an
        # incremental build incremental.
        #
        # **The cost of that, so it is not paid twice**: a source file
        # *removed* from the tree stays here, and its object stays in
        # obj/, and the link picks it up. Renaming platform/lp_gavel.c to
        # lp_layer2.c on 2026-09-22 linked both -- two copies of a 24 KB
        # buffer, and 4.8% of the RAM budget gone for no visible reason.
        # After deleting or renaming a source, remove its copy and its
        # object here:
        #
        #   rm -f ~/.cache/loopy-attorney-build/platform/lp_gone.[ch] \
        #         ~/.cache/loopy-attorney-build/obj/platform/lp_gone.[od]
        rsync -a --exclude obj/ --exclude build/ --exclude '.git/' \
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

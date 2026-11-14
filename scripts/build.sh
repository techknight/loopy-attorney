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
#   With no arguments it is a release build, and also fills release/.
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

# zopfli packs the game's data into the 4 MB the cartridge has: with
# zlib's packing (tools/aa_deflate.py's fallback) the ROM overflows by
# some 160 KB, and the linker's message for it says nothing of why.
ZOPFLI="${ATTORNEY_ZOPFLI:-$HOME/tools/zopfli/zopfli}"
if [ ! -f "$ZOPFLI" ] || [ ! -x "$ZOPFLI" ]; then
    echo "zopfli not found at $ZOPFLI." >&2
    echo "The game only fits the 4 MB cartridge packed with zopfli. Run" >&2
    echo "scripts/setup-toolchain.sh, which builds it there, or point" >&2
    echo "ATTORNEY_ZOPFLI at a zopfli executable." >&2
    exit 1
fi

# Its results are cached, so only a first build pays for it: say so, or it
# looks hung.
DEFLATE_CACHE="$HOME/.cache/loopy-attorney-deflate"
if [ -z "$(ls -A "$DEFLATE_CACHE" 2>/dev/null)" ]; then
    echo "First build: packing the game's data with zopfli takes a few minutes"
    echo "(about five CPU-minutes, spread over every core). Later builds reuse"
    echo "the results from $DEFLATE_CACHE."
fi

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
        mkdir -p "$SRC/obj"
        for f in LoopyAttorney.bin LoopyAttorney-little-endian.bin obj/LoopyAttorney.elf; do
            [ -f "$WORK/$f" ] && cp "$WORK/$f" "$SRC/$f"
        done
        ;;
    *)
        "$MAKE" -C "$SRC" WONDERFUL_TOOLCHAIN="$WF" "$@"
        ;;
esac

# A plain release build (no arguments) also files its ROM under release/
# by the No-Intro convention, the version from the newest v* tag (the one
# the splash shows): the native image, and the little-endian one of the
# same name in release/LittleEndian-for-MAME/. Builds with any switch are
# test builds and leave release/ alone.
[ "$#" -eq 0 ] || exit 0
TITLE="Phoenix Wright - Ace Attorney (USA)"
VER="$(sed -n 's/^#define AA_VERSION "\(.*\)"$/\1/p' "$SRC/src/aa_gen/aa_version.h")"
[ -n "$VER" ] || VER=v0.0
NAME="$TITLE ($VER) (Aftermarket) (Unl).bin"
LE="$SRC/release/LittleEndian-for-MAME"
mkdir -p "$LE"
# An older version's copies go, each by its name, so the folder holds one.
for f in "$SRC/release/$TITLE (v"*") (Aftermarket) (Unl).bin" \
         "$LE/$TITLE (v"*") (Aftermarket) (Unl).bin"; do
    if [ -f "$f" ] && [ "$(basename "$f")" != "$NAME" ]; then
        python3 "$SRC/scripts/delete-files.py" "$f"
    fi
done
cp "$SRC/LoopyAttorney.bin" "$SRC/release/$NAME"
cp "$SRC/LoopyAttorney-little-endian.bin" "$LE/$NAME"
echo "release/$NAME (and release/LittleEndian-for-MAME/)"

# Whether this is the released ROM, byte for byte (tools/aa_releases.txt).
SUM="$(sha1sum "$SRC/LoopyAttorney.bin" | cut -d' ' -f1)"
REL="$(awk -v s="$SUM" '$2 == s { print $1; exit }' "$SRC/tools/aa_releases.txt")"
if [ -n "$REL" ]; then
    echo "Identical to the released $REL ROM (sha1 $SUM)."
elif grep -q "^$VER " "$SRC/tools/aa_releases.txt"; then
    echo "Not identical to the released $VER ROM (sha1 $SUM). That is expected"
    echo "if the source has changed since $VER. If it has not, the likely"
    echo "cause is another zopfli: scripts/setup-toolchain.sh builds the one"
    echo "the release was packed with."
fi

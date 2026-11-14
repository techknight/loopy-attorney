#!/bin/bash
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Install the SuperH (SH-1) cross-compiler the ROM build needs: the
# Wonderful Toolchain's gcc-sh-elf package (https://wonderful.asie.pl/).
#
# Linux (x86-64 or AArch64; WSL2 on Windows counts): everything goes into
# ~/wonderful, which needs no root. Set WONDERFUL_TOOLCHAIN to install
# elsewhere (/opt/wonderful is the conventional system-wide location and
# needs root to write).
#
# macOS (Apple Silicon, macOS 26 or later -- the only Mac the toolchain
# supports): Wonderful's own installer is run, because it signs the
# binaries and only knows /opt/wonderful; it asks a couple of questions.
#
# Usage:
#   scripts/setup-toolchain.sh
#   WONDERFUL_TOOLCHAIN=/opt/wonderful scripts/setup-toolchain.sh   (Linux)
#
set -e

BOOTSTRAP_BASE="https://wonderful.asie.pl/bootstrap"
os="$(uname -s)"
arch="$(uname -m)"

case "$os" in
    Linux)
        WF="${WONDERFUL_TOOLCHAIN:-$HOME/wonderful}"
        case "$arch" in
            x86_64)          tarball="wf-bootstrap-x86_64.tar.gz" ;;
            aarch64|arm64)   tarball="wf-bootstrap-aarch64.tar.gz" ;;
            *) echo "No Wonderful Toolchain bootstrap for Linux/$arch." >&2; exit 1 ;;
        esac
        echo "Installing the Wonderful Toolchain into: $WF"
        # Bootstrap wf-pacman if it is not already there. It resolves its own
        # paths relative to the binary, so an unpacked-in-place install works.
        if [ ! -x "$WF/bin/wf-pacman" ]; then
            echo "==> Fetching bootstrap ($tarball)"
            mkdir -p "$WF"
            tmp="$(mktemp -d)"
            curl -fsSL -o "$tmp/wf-bootstrap.tar.gz" "$BOOTSTRAP_BASE/$tarball"
            tar xzf "$tmp/wf-bootstrap.tar.gz" -C "$WF"
            rm -rf "$tmp"
        else
            echo "==> wf-pacman already present, skipping bootstrap"
        fi
        ;;
    Darwin)
        WF="/opt/wonderful"
        if [ "$arch" != "arm64" ]; then
            echo "The Wonderful Toolchain supports Apple Silicon Macs only (found $arch)." >&2
            exit 1
        fi
        if [ ! -x "$WF/bin/wf-pacman" ]; then
            echo "==> Running Wonderful's installer (it will ask a few questions)"
            tmp="$(mktemp -d)"
            curl -fsSL -o "$tmp/wf-installer.sh" "$BOOTSTRAP_BASE/wf-installer.sh"
            chmod +x "$tmp/wf-installer.sh"
            "$tmp/wf-installer.sh"
            rm -rf "$tmp"
        else
            echo "==> wf-pacman already present in $WF"
        fi
        if [ ! -x "$WF/bin/wf-pacman" ]; then
            echo "ERROR: $WF/bin/wf-pacman not found after the installer ran." >&2
            exit 1
        fi
        ;;
    *)
        echo "Unsupported host '$os'. Linux, WSL2 on Windows, or an Apple Silicon Mac." >&2
        exit 1
        ;;
esac

export PATH="$WF/bin:$PATH"

echo "==> Syncing package databases"
wf-pacman -Syu --noconfirm

echo "==> Installing toolchain-gcc-sh-elf"
wf-pacman -S --noconfirm toolchain-gcc-sh-elf

CC="$WF/toolchain/gcc-sh-elf/bin/sh-elf-gcc"
if [ ! -x "$CC" ]; then
    echo "ERROR: expected compiler not found at $CC" >&2
    exit 1
fi

# zopfli, the DEFLATE encoder the build packs the game's data with
# (tools/aa_deflate.py): ordinary DEFLATE streams, about 6 % smaller than
# zlib's -- some 200 KB on a 4 MB cartridge that needs them. Built from
# source into ~/tools/zopfli at the commit the releases were packed with
# (another commit packs differently, so the ROM would not match a release
# byte for byte). scripts/build.sh will not start without it: packed with
# zlib, the game overflows the cartridge. Needs git, a C compiler and make.
ZOPFLI_DIR="$HOME/tools/zopfli"
ZOPFLI_COMMIT=34db040b59e371d5191608de85f73521643934ec
if [ ! -x "$ZOPFLI_DIR/zopfli" ]; then
    echo "==> Building zopfli into $ZOPFLI_DIR"
    mkdir -p "$HOME/tools"
    if [ ! -d "$ZOPFLI_DIR/.git" ]; then
        git clone https://github.com/google/zopfli.git "$ZOPFLI_DIR"
    fi
    git -C "$ZOPFLI_DIR" fetch --quiet origin "$ZOPFLI_COMMIT" || true
    git -C "$ZOPFLI_DIR" checkout --quiet "$ZOPFLI_COMMIT"
    make -C "$ZOPFLI_DIR" -s zopfli
else
    echo "==> zopfli already built in $ZOPFLI_DIR"
fi

echo
echo "Installed:"
"$CC" --version | head -1
echo "zopfli: $ZOPFLI_DIR/zopfli"
echo
echo "Now build with:"
echo "  scripts/build.sh"
echo "(it finds the toolchain in $WF on its own; the ROM goes in ../resources or"
echo " wherever ATTORNEY_ROM_DIR points -- see README.md, Getting started)"

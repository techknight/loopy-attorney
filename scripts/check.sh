#!/bin/bash
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Everything that must be green before a commit: the host build's selftests
# under the sanitisers and the guard against ROM-derived bytes in the tree.
# Extended as the milestones add checks (goldens, codec round-trips against
# the ROM, the script walker, the audio bake, the size budget, cited.py
# non-regression).
#
# Usage: scripts/check.sh
#
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
cd "$SRC"

echo "== host selftest"
MAKE="$(command -v gmake || command -v make)"   # GNU make; gmake on macOS
"$MAKE" -s -f Makefile.host check

echo "== tree guard"
scripts/hooks/pre-commit --all

echo "== check.sh: all green"

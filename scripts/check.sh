#!/bin/bash
# Loopy Attorney
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Everything that must be green before a commit: the host build's selftests
# under the sanitisers; the tools' own selftests; the checks that read the
# user's ROM (set ATTORNEY_ROM_DIR, default ../resources) -- the pack, the
# audio bake, the script walker over every part of cases 1-4 against its
# golden, the hotspot reach, the per-section goldens and the cited-address
# record; the 4 MB budget; the routines that must run from work RAM; and
# the guard against ROM-derived bytes in the tree. The goldens are hashes
# only (test/golden/).
#
# Usage: scripts/check.sh
#
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
cd "$SRC"

echo "== host selftest"
MAKE="$(command -v gmake || command -v make)"   # GNU make; gmake on macOS
"$MAKE" -s -f Makefile.host check

echo "== tool selftests"
python3 tools/aa_codec.py --selftest
python3 tools/aa_lz.py --selftest
# The committed test vectors are what the generator writes.
python3 tools/mk_inflate_vectors.py >/dev/null
git diff --quiet -- host/inflate_vectors.h || {
    echo "host/inflate_vectors.h differs from what tools/mk_inflate_vectors.py writes" >&2
    exit 1
}

echo "== against the ROM"
python3 tools/aa_script.py --check
python3 tools/aa_anim.py --check
python3 tools/aa_census.py --sound >/dev/null
# The examine hotspots, and the per-section room code that installs
# them. The section generator walks the eight "enter a room" routines
# symbolically and refuses on any instruction, call or store outside the
# vocabulary it models, and on a hotspot table no room installs; the
# reach check says every hotspot can still be touched, which the
# original's own test does not guarantee by construction (it has a gap
# the port keeps).
python3 tools/aa_spot_gen.py --check
python3 tools/aa_section_gen.py --check
python3 tools/aa_cursor_gen.py --check
python3 tools/aa_present_gen.py --check
python3 tools/aa_xexam_gen.py --check
python3 tools/aa_iface_gen.py --check
python3 tools/aa_title_gen.py --check
# The audio bake: the sequences follow, the tables match the golden's
# hashes, every note gets its off and every song fits the wire.
python3 tools/aa_seq.py --check
python3 tools/aa_audio.py --selftest --check --no-write
# Every part walked on the host, its report hashed: a change to the
# core that moves any path moves a hash (test/golden/walk_sha1.txt).
python3 tools/aa_walk_golden.py --check
python3 tools/aa_spot_reach.py --check
python3 tools/aa_golden.py --check
# The sources' citations: none pointing nowhere that is not recorded
# (needs the Ghidra export; skipped without it).
python3 tools/aa_cited_check.py --check
# Every call, table and global inside a cited routine accounted for: a
# routine the port cites is followed whole, or the rest is recorded
# (test/golden/sites_accounted.txt; skipped without the export).
python3 tools/aa_coverage.py --check
python3 tools/aa_pack_check.py
echo "== the 4 MB budget"
python3 tools/aa_budget.py --check
echo "== the hot code in work RAM"
python3 tools/aa_ramfunc_check.py --check
# The on-chip copy, run in tools/lp_cost.py's interpreter against a plain
# copy (skipped when nothing is built).
python3 tools/lp_cost.py copytest obj/LoopyAttorney.elf

echo "== tree guard"
bash scripts/hooks/pre-commit --all

echo "== check.sh: all green"

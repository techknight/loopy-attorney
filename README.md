# Loopy Attorney

A port of the first Ace Attorney game to the Casio Loopy: the English script
of the Nintendo DS release, cases 1 to 4.

**Status: in progress.** The ROM this builds boots as the DS does -- the
CAPCOM logo, the title, New Game or Continue, the episode select -- and
runs the game's own script, states and screens from there
(`platform/lp_game.c`), with the music and effects baked for the synth
(`tools/aa_audio.py`, not yet listened to) and the DS's save question
at each section's end and from Start. On the host, every part of cases 1-4 walks to its case's end. See
"Milestones" below.

Nothing from the game is in this repository: no code, art, script, music or
tables. Everything is extracted at build time from a ROM image you supply.

## What you need

- Your own dump of **Phoenix Wright: Ace Attorney (USA)** for the Nintendo
  DS, game code `AGYE`, or of the Japanese release, **Gyakuten Saiban:
  Yomigaeru Gyakuten** (`AGYJ`), which carries the same English script.
  The build checks the image by SHA-1 and reads nothing else:

  | Image | SHA-1 |
  |---|---|
  | Phoenix Wright - Ace Attorney (USA).nds | `0631d0cd418ac4f1cbc387a85303c8ad8b104d58` |
  | Gyakuten Saiban - Yomigaeru Gyakuten (Japan) (En,Ja).nds | `056070f41424f4a7f1613edcc97f4118db01c186` |

  Either builds the same cartridge, byte for byte: the tables the tools
  read are at different ARM9 addresses in the two, and
  `tools/aa_facts.py` holds both sets. With both present the USA image
  is used; `ATTORNEY_ROM_SHA1` picks the other. Put the image in
  `../resources` (beside this repository), or point `ATTORNEY_ROM_DIR` at
  the directory that holds it.
- Linux, macOS or WSL2 with GNU make 4.3+, python3, rsync and dd.
- The [Wonderful Toolchain](https://wonderful.asie.pl/)'s `sh-elf-gcc`;
  `scripts/setup-toolchain.sh` installs it. The build finds it in
  `/opt/wonderful` or `~/wonderful`.
- [zopfli](https://github.com/google/zopfli), which packs the game's data
  about 6 % tighter than zlib -- some 200 KB, which the 4 MB cartridge
  needs. `scripts/setup-toolchain.sh` builds it into `~/tools/zopfli`
  (`ATTORNEY_ZOPFLI` names another copy). Its results are cached in
  `~/.cache/loopy-attorney-deflate`, so only a first build is slow.

## Building

    scripts/build.sh

produces

- `LoopyAttorney.bin`: native byte order, for LoopyMSE and the Floopy Drive
- `LoopyAttorney-byteswapped.bin`: for flashers that expect swapped words
- `LoopyAttorney.elf`: the same with DWARF, for debugging

`scripts/check.sh` runs everything that must pass before a commit.
`scripts/setup-hooks.sh` installs the pre-commit guard that keeps
ROM-derived bytes and screenshots out of the repository.

## The rules of this port

- **The port is driven by the original's code.** Every behaviour, timing,
  animation and table is traced to the routine or data structure it came
  from in the DS game, and cited where it is implemented (`sub_02XXXXXX`
  addresses in the USA ROM's ARM9 binary). Emulator observation only ever
  verifies a result derived from the disassembly; it is never the source.
  Whatever cannot be traced stays unported.
- **One screen.** The DS shows the game on its top screen and its controls
  on the touch screen. Here the top screen is drawn pixel for pixel in the
  top 192 lines of the Loopy's 224, a 32-line status strip sits under it,
  and the touch screen's functions work the way the Game Boy Advance
  original (Gyakuten Saiban, 2001) already worked them on one screen. That
  game is a reference for behaviour only; the build does not read it.
- **The pad or the XN-110 mouse.** Every screen works with either: the
  mouse's clicks stand for the pad's keys (DIFFERENCES.md, "Input").
- **Every deviation is declared** in [DIFFERENCES.md](DIFFERENCES.md).
- **How it is built**: [docs/architecture.md](docs/architecture.md);
  what it costs on the console: [docs/perf.md](docs/perf.md).
- **One 4 MB cartridge.** The SH7021's cartridge window is 4 MB and the
  whole game has to fit it.

## Layout

    boot/       SH-1 startup and vector table (loopy-homebrew-template)
    include/    Loopy hardware and BIOS headers
    platform/   the Loopy backend: video, input, clock, save, sound glue
    platform/lps/   the sound library: MIDI driver, sequencer, effects
    src/        the game core, free of hardware dependencies
    src/aa_gen/ generated from your ROM at build time; never committed
    host/       native harness for the core (sanitisers, tests)
    tools/      linker scripts, ROM checksum, extractor and bake tools
    assets/     hand-made inputs only (instrument and effect maps)
    test/       goldens: hashes only
    scripts/    build, check, emulator capture, hooks

## Milestones

- [x] M0: build skeleton, test card, host harness, commit guard
- [x] M1: extraction tools, archive formats, size census (the 4 MB gate:
      cases 1-4 fit, about 3.9 MB, with DEFLATE-packed assets and nothing cut)
- [x] M2: script interpreter and text, running on the host
- [x] M3: first scene on the Loopy
- [x] M4: characters, animation, effects
- [ ] M5: court mechanics (the trial's states and screens are in and
      case 1 plays from the boot on the emulator; the console's verdict
      is what closes it)
- [ ] M6: investigation mechanics (built and walked on the host, the
      first investigation captured on the emulator; the Loopy playthrough
      of case 2's first day is what closes it)
- [ ] M7: audio (the music and the effects are baked and wired to the
      synth; the listening session is what closes it)
- [ ] M8: all four cases, final packing
- [ ] M9: title, episode select, save (the title, the select, the save
      question at a section's end and from Start, the erase prompt and
      the case-end reveal are in; the episode art is to come)
- [ ] M10: hardware performance pass, release

## Licence

GPL-2.0-or-later; see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for the
third-party parts. Ace Attorney is Capcom's; this project is not affiliated
with or endorsed by Capcom, Nintendo or Casio.

# Loopy Attorney

[![Part of Sticker Shock](docs/badge-event.svg)](https://loopystickershock.com/)

A port of the first Ace Attorney game to the Casio Loopy: the English script
of the Nintendo DS release, cases 1 to 4.

The ROM this builds boots as the DS does -- the CAPCOM logo, the title,
New Game or Continue, the episode select -- and runs the game's own
script, states and screens from there (`platform/lp_game.c`), with the
music and effects baked for the Loopy's synth (`tools/aa_audio.py`) and
the DS's save question at each section's end and from Start. On the
host, every part of cases 1-4 is walked to its case's end by the tests.

![Investigating the Global Studios main gate, the security guard waving](docs/studio.png) ![Phoenix in court](docs/gameplay.png)

Nothing from the game is in this repository but a few screenshots in
`docs/` and the photo of printed stickers below: no code, art, script,
music or tables. Everything is extracted at build time from a ROM image you supply.

## New features

Two things the Loopy can do that the DS cannot:

- **Optional mouse support.** Casio's XN-110 mouse plays the whole game,
  every screen from the title to the credits, with its two buttons: click
  an answer, a court-record item, a spot to examine or a key named on the
  status strip; the right button is B. The pad stays fully supported: the
  two share the controller port, and the game follows whichever is
  plugged in. ([DIFFERENCES.md](DIFFERENCES.md), "Input".)

  <img src="docs/mouse.jpg" width="240" alt="The Casio Loopy mouse, XN-110">

- **Stickers.** The Loopy's built-in sticker printer prints from the game:
  any piece of evidence or any profile from the court record (press Start
  on a record screen), or a whole screen of the game, the scene alone
  without the text box (hold Down to hide the box, then press Start).
  ([DIFFERENCES.md](DIFFERENCES.md), "Stickers".)

  <img src="docs/stickers.jpg" width="480" alt="Two stickers printed by the port on a Loopy: Gumshoe's profile picture and a scene of a boat on a lake">

The rest of the port's own additions -- the settings on the title, the
peek under the text box, the Sticker Shock screen -- are in
[DIFFERENCES.md](DIFFERENCES.md) with everything else that differs from
the DS.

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
  Any file name will do: the build looks at every `.nds` file in that
  directory, and at every `.nds` inside a `.zip` there, and takes the one
  whose SHA-1 it knows. A trimmed dump is fine too: the build pads it back
  to full size before checking it. If nothing matches, it says what it
  found and why it was refused.
- Linux, macOS or WSL2 with GNU make 4.3+, python3, git, rsync, dd, and a
  native C compiler (`cc`; it builds zopfli, and `scripts/check.sh`
  builds the host tests with it under the address and undefined-behaviour
  sanitisers). On Windows, clone and build from a WSL2 shell.
- The [Wonderful Toolchain](https://wonderful.asie.pl/)'s `sh-elf-gcc`;
  `scripts/setup-toolchain.sh` installs it. The build finds it in
  `/opt/wonderful` or `~/wonderful`.
- [zopfli](https://github.com/google/zopfli), which packs the game's data
  about 6 % tighter than zlib -- some 200 KB, which the 4 MB cartridge
  needs. `scripts/setup-toolchain.sh` builds it into `~/tools/zopfli`
  (`ATTORNEY_ZOPFLI` names another copy); the build stops at once if it
  is missing, since packed with zlib the game overflows the cartridge by
  some 160 KB. Its results are cached in
  `~/.cache/loopy-attorney-deflate`, so only a first build is slow.

## Building

    scripts/build.sh

produces

- `LoopyAttorney.bin`: native byte order, for LoopyMSE and the Floopy Drive
- `LoopyAttorney-little-endian.bin`: little endian, for MAME
- `obj/LoopyAttorney.elf`: the same with DWARF, for debugging

and files the same ROM under `release/`, named by the
[No-Intro](https://wiki.no-intro.org/index.php?title=Naming_Convention)
convention with the version from the newest `v*` tag:
`Phoenix Wright - Ace Attorney (USA) (v1.0) (Aftermarket) (Unl).bin`, with
the little-endian copy of the same name in `release/LittleEndian-for-MAME/`.
A build given any argument is a test build and leaves `release/` alone.
A release build ends by saying whether its ROM is byte-identical to the
released one of that version (`tools/aa_releases.txt` lists their
SHA-1s). The version comes from git, or, in a copy downloaded as a zip
from GitHub, from `tools/aa_version_archive.txt`, which GitHub fills in.

Arguments go on to make (`scripts/build.sh PROFILE=1`; the switches are
in [docs/perf.md](docs/perf.md)). A tree on a Windows drive (`/mnt/...`)
is built from a copy in `~/.cache/loopy-attorney-build`, because
compiling on the Windows drive is slow; the ROMs are copied back.

`scripts/check.sh` runs everything that must pass before a commit.
`scripts/setup-hooks.sh` installs the pre-commit guard that keeps
ROM-derived bytes and screenshots (all but the few in `docs/`) out of
the repository.

## Playing

Write `LoopyAttorney.bin` to a Floopy Drive, or open it in LoopyMSE
(LoopyMSE and the Loopy BIOS images it needs are not part of this
repository). The game saves to the cartridge's battery RAM; the
ROM's header declares 32 KB of it, which is all the game uses
(the Floopy Drive has 128).

The pad plays the whole game, and so does the XN-110 mouse with its two
buttons. The DS's touch-screen controls become pad keys, named on the
status strip under the picture whenever the game offers them:

| Loopy | What it does |
|---|---|
| A | read on; choose; examine; the next statement |
| B | back; the statement before; held, skip the text |
| C | present from the court record (the DS's X) |
| L | press a statement; pan a wide room |
| R | the court record; present during a testimony; Evidence or Profiles |
| Start | the menu: save and suspend |

[DIFFERENCES.md](DIFFERENCES.md), "Input", has the whole mapping and
how the mouse works. Holding B and R at power-on offers to erase the
save.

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

## Licence

GPL-2.0-or-later; see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md) for the
third-party parts: the start-up code and hardware headers are Kasami's
loopy-homebrew-template (zlib), and the music sequencer is adapted from
LoopyDOOM (GPL). Ace Attorney is Capcom's; this project is not affiliated
with or endorsed by Capcom, Nintendo or Casio.

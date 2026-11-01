# Notices and attribution

This port is licensed **GPL-2.0-or-later**; the full text is in `LICENSE`.

Nothing from Ace Attorney -- code, art, script, tables, music or sound -- is
in this repository. Every such thing is extracted at build time from a ROM
image the user supplies (see README.md).

## Third-party code

| Path | Origin | Licence |
|---|---|---|
| `boot/`, `include/`, `tools/*.ld`, `tools/fixrom.py`, `platform/serial.c`, the SCI1 setup in `platform/lps/lps_port.h` | [Kasami's loopy-homebrew-template](https://github.com/kasamikona/loopy-homebrew-template), altered for this port | zlib (notice in `LICENSE-loopy-template.txt`); alterations GPL-2.0-or-later |
| the event-stream sequencer and sounding-note bitmaps in `platform/lps/lps_seq.*` and `platform/lps/lps_midi.*` | adapted from [LoopyDOOM](https://github.com/ThroatyMumbo/LoopyDOOM)'s `platform/i_music_loopy.c` | GPL-2.0-or-later |
| the sticker print's sequence and recovery in `platform/lp_print.c`, and the head-temperature poll's address in `tools/loopy.ld` | [LoopyDOOM](https://github.com/ThroatyMumbo/LoopyDOOM)'s printing, by way of the author's loopy-photo-cart | GPL-2.0-or-later |

The Loopy backend (`platform/lp_*`), the build scripts, the capture and
Ghidra tooling and the sound library (`platform/lps/`, `tools/lps_*.py`,
`tools/programs.json`) come from the author's earlier Loopy ports
(Shanghai: Triple Threat, Puzzle Bobble, Prince of Persia) and sound
library, all GPL-2.0-or-later. Everything else is this port's own work,
GPL-2.0-or-later.

The Casio Loopy BIOS, the uPD937 sample ROM and the Nintendo DS and Game Boy
Advance BIOSes are proprietary and are never vendored or redistributed. The
emulators used for verification (LoopyMSE, BizHawk) are separate projects
with their own licences and are not part of this repository. LoopyMSE was
a source of facts about the Loopy's hardware; none of its code is used
here.

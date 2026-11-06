# Notices and attribution

This port is licensed **GPL-2.0-or-later**; the full text is in `LICENSE`.

Nothing from Ace Attorney -- code, art, script, tables, music or sound -- is
in this repository, apart from three screenshots of the port running
(`docs/title.png`, `docs/lobby.png`, `docs/gameplay.png`) and a photo
of two stickers it printed (`docs/stickers.jpg`), shown to illustrate
it. Every
such thing is extracted at build time from a ROM image the user supplies
(see README.md).

Ace Attorney, Phoenix Wright and Gyakuten Saiban are trademarks of Capcom
Co., Ltd.; Nintendo DS is a trademark of Nintendo; Loopy is a trademark of
Casio Computer Co., Ltd. This port is not affiliated with or endorsed by
any of them.

## Third-party code

| Path | Origin | Licence |
|---|---|---|
| `boot/`, `include/`, `tools/*.ld`, `tools/fixrom.py`, `platform/serial.c`, the SCI1 setup in `platform/lps/lps_port.h` | [Kasami's loopy-homebrew-template](https://github.com/kasamikona/loopy-homebrew-template), altered for this port | zlib (notice in `LICENSE-loopy-template.txt`); alterations GPL-2.0-or-later |
| the event-stream sequencer and sounding-note bitmaps in `platform/lps/lps_seq.*` and `platform/lps/lps_midi.*` | adapted from [LoopyDOOM](https://github.com/ThroatyMumbo/LoopyDOOM)'s `platform/i_music_loopy.c` | GPL-2.0-or-later |
| the sticker print's sequence and recovery in `platform/lp_print.c`, and the head-temperature poll's address in `tools/loopy.ld` | [LoopyDOOM](https://github.com/ThroatyMumbo/LoopyDOOM)'s printing, by way of the author's loopy-photo-cart | GPL-2.0-or-later |
| the splash's lettering in `platform/lp_splash_art.h` | [Home Video](https://ggbot.itch.io/home-video-font) and [Public Pixel](https://ggbot.itch.io/public-pixel-font) by GGBotNet, from the author's loopy-photo-cart's tables of them | CC0 1.0 |
| the Sticker Shock mark (`platform/lp_splash_art.h`) and badge (`docs/badge-event.svg`) | the author's Sticker Shock event (loopystickershock.com) | the author's own |
| the photo of the Loopy mouse (`docs/mouse.jpg`) | [Casio-Loopy-Mouse.jpg](https://commons.wikimedia.org/wiki/File:Casio-Loopy-Mouse.jpg), photo by Evan-Amos, Wikimedia Commons (500 px copy) | public domain |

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

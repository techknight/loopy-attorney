# How the port is built

This is the map for someone arriving at the code: what lives where, how
a frame runs, how the game's data gets from your ROM into the cartridge,
and how the pieces are tested. The rules the code keeps are in the
README; what differs from the DS is in [DIFFERENCES.md](../DIFFERENCES.md).

## Three layers

    src/        the game core: the DS game's logic, transcribed routine by
                routine, with no hardware in it
    platform/   the Casio Loopy backend: the screen, the pad, the clock,
                the sound, the save -- the half of every `AaPort_*` call
                that draws or plays something
    host/       a native build of the same core, for tests and for walking
                the whole script without a console

The core never touches hardware. Where the DS game would draw, play,
load or save, the core calls an `AaPort_*` function, declared in the
core's headers and defined twice: once in `platform/` for the Loopy and
once in `host/port.c` for the tests, which records what was asked
(`port_trace`) instead of doing it.

**Citations.** Every routine in `src/` names the DS routine it was read
from (`sub_02XXXXXX`, an address in the USA ROM's ARM9 binary, or a
table's or literal's address), and its comments say what was read and
what is a stand-in. Some comments also name the author's reading notes
(`notes\docs\*.md`, and a few reports under `notes\`); those notes are
not part of this repository, and the code's own comments carry what a
reader needs.
`tools/cited.py` and `tools/aa_cited_check.py` check the citations
against a disassembly's routine list when one is at hand.

## The frame

The DS's main loop, and so the port's (`platform/lp_game.c`), runs in
this order every frame:

| step | core | what |
|---|---|---|
| the script | `AaVm_Frame` (`src/aa_vm.c`) | the interpreter: opcodes, text, waits |
| the window | `AaFrame_Window` (`src/aa_frame.c`) | the dialogue box's slide |
| the item icon | `AaFrame_IconWindow` | the evidence window's growth |
| the shake and the game state | `AaFrame_Shake`, `AaState_Run` (`src/aa_state.c`) | what the screen is doing: dialogue, investigation, testimony, cross-examination, the record, the verdict, the title |
| the touch machine | `AaTouch_Frame` (`src/aa_touch*.c`) | the DS's second screen as a state machine: menus, the record, the choice |
| the objects | `AaAnim_Frame` (`src/aa_anim.c`) | characters and props, their animations and cues; not while a picture is being loaded |
| the scene | `AaFrame_Scroll` | the background's pan |
| the fade | `AaFrame_Fade` | the screen fade and the palette effects |

When the script asks for a picture, the DS runs its loader instead of
all of that for the frame; so does the port. Then the platform draws,
in the DS's layer order: the background, the characters, the layer-2
picture, the menus, the dialogue box and its text, the interface
sprites, the status strip, and the palette with the fade applied.

`platform/lp_main.c` is the entry point. It builds one of several ROMs
by `SCENE=` (make): `game` (the default), `message` (a harness that runs
one section from one message, for bring-up and captures), `audio` (every
track and effect from the pad), and `testcard`, `text` and `picture`
(a test card, the font and the pictures alone).

## The game's data

Nothing from the game is in this repository. At build time the tools
read your ROM (checked by SHA-1, `tools/aa_rom.py`) and write
`src/aa_gen/`, which is gitignored and stamped so the commit guard
refuses it:

- **the asset pack** (`tools/aa_pack_gen.py` and its helpers): every
  background, sprite pair, court-record item, button and interface piece
  cases 1-4 use, re-quantised where the Loopy's palette needs it and
  DEFLATE-packed, with an index (`aa_pack_gen.h`, `src/aa_pack.c`);
- **the script** (`tools/aa_script_gen.py`): the sections packed in
  chunks, read through a two-chunk window (`src/aa_script_data.c`);
- **the tables** the core reads by name: animation slots, pictures'
  flags, hotspots, the investigation's per-section room code as small
  decision trees (`tools/aa_section_gen.py`), present tables, the font,
  the dialogue box, the title's words, and more (`tools/aa_*_gen.py`,
  one header each);
- **the audio** (`tools/aa_audio.py`): the SSEQ sequences followed
  (`tools/aa_seq.py`), their waves read (`tools/aa_sbnk.py`,
  `tools/aa_wave.py`), mapped to the synth's presets by the hand-made
  `assets/audio/instruments.toml`, and the effects designed in
  `assets/audio/sfx.toml`.

`tools/aa_budget.py` sizes all of it against the 4 MB cartridge window
and fails the check when it does not fit.

## The screen

The DS's top screen is the top 192 lines of the Loopy's 224, pixel for
pixel. Everything is composited into one 8-bit bitmap (`platform/
lp_video.c`, BM0) over a backdrop the background picture fills; the
Examine cursor alone uses a tile layer and a few hardware sprites. The
palette is one 256-entry table shared by the picture, the characters
and the text, which is why the pack re-quantises pictures to 176
colours and the interface sprites take the nearest live colours.

The 32 lines below are the **status strip** (`platform/lp_strip.c`): the
DS's touch screen has no counterpart, so the strip names the pad
buttons the game is offering at that moment -- A Next, R Record, the
investigation's Examine / Move / Talk / Present, a testimony's Press.
Every label is the original's own test for
that key, transcribed.

## The mouse

With an XN-110 mouse on the port, an arrow follows it and every screen
works from its two buttons (`src/aa_mouse.c`, `platform/lp_mouse.c`):
each frame the drawing registers what can be clicked -- a strip word, a
list's item, a grid's slot, a point in the view -- and a click becomes the
pad keys that choice would take, so the game itself only ever sees the
pad. The right button is B. [DIFFERENCES.md](../DIFFERENCES.md), "Input",
has the whole mapping.

## Sound and save

The Loopy's synth is driven by the sound library in `platform/lps/`
(MIDI queue, sequencer, effect engine). `platform/lp_sound.c` holds the
game's six sound calls over it and the tables `tools/aa_audio.py` baked.

The cartridge's battery RAM (the header declares 32 KB; the blocks and
their offsets are in `platform/lp_save.h`, and a game build fails if one
outgrows its room) holds one record
(`platform/lp_port.c`, `platform/lp_save.c`): the part to continue from,
the progress that unlocks the episodes, and the places. The game's own
save question writes it (`src/aa_save.c`: game state 10 and touch state
`0F`, asked at each section's end and from Start), and the erase prompt
at power-on clears it (game state 14, touch state `1C`).

A save from Start also writes a suspended game after that record
(`platform/lp_game.c`, `LP_GameSuspend*`): the core's records as Start
found them, made position-free (the script's place as a section offset,
each object's frame as an offset in its animation), with the box's text
and the sprites; Continue reads it back in game state 13's sub-state 8
and `AaSave_Resume` (`src/aa_save.c`) rebuilds the screen from it.
The title's settings (`src/aa_settings.c`) are one byte in a block of
their own at the end, so erasing the save leaves them.

## Testing

`scripts/check.sh` runs everything that must pass before a commit:

- **the host selftests** (`make -f Makefile.host check`): the core built
  natively under the address and undefined-behaviour sanitisers, with
  some fourteen hundred checks of transcribed behaviour (`host/vm_test.c`
  and its neighbours);
- **the walks** (`tools/aa_walk_golden.py`): `aahost walk` and `aahost
  invest` play every part of cases 1-4 without a person -- pressing
  every statement, presenting what the trial tables name, examining,
  talking, moving and presenting through every investigation, and going
  round every choice -- to each case's closing card; each walk's report
  is hashed into `test/golden/walk_sha1.txt`, so a change to the core
  that moves any path shows;
- **the goldens** of what the tools extract (`test/golden/`), hashes
  only;
- the generators' own checks, the pack's round trip through the C
  decoders, the audio's wire budget, the size budget, and the tree guard
  that keeps game data and screenshots out of the repository.

`scripts/capture.ps1` (Windows PowerShell) runs a ROM under LoopyMSE
and photographs its window; the harness ROM (`SCENE=message`) and the game ROM's
`LP_GAME_AUTO` get to a given moment without a person, and a few more
`LP_GAME_*` switches (`platform/lp_game.c`) reach the save question, the
erase prompt, a case's end or a choice left for the record. What a frame
costs, and how to measure it on the console, is in [perf.md](perf.md).

For a look at every screen of a case, `make ROUTE=<case>` builds the
**route player**: the host walker's decisions for that case, logged by
`WALK_ROUTE`, pruned to the actions that moved the story and validated
on the host by `tools/aa_route_gen.py` (`make route`, which needs
`aahost`), are baked into `src/aa_gen/aa_route_gen.h` and replayed on
the pad by `src/aa_route.c` -- each screen at rest answered with the
next step's key, the text fast-forwarded with B, every new screen held
still for a timed screenshot -- from the case's first card to its
closing card. `platform/lp_route.c` prints each step to the serial
port and the strip. It is a test driver, with one stand-in (the
penalty count kept at five); nothing of it is in a shipping build.

`make FOOTAGE=<case>` plays the same steps as a player would, for
recording a console: it starts at the title and goes through New Game
and the episode select, types each line at the script's speed and
leaves it up to be read (`AaRoute_Pace`), with no fast-forward, no
readout, no serial output and the penalties left standing, and stops
at the case's closing card. `ROUTE_FOOTAGE=1` in the environment gives
`aahost route` the same pace.

# What differs from the Nintendo DS original

Anything not listed here is meant to be the original's behaviour; if you
find something that differs, it is a bug and worth reporting. Each entry
names the reason and, where one exists, the build switch that changes it.
The reference is Phoenix Wright: Ace Attorney (USA), Nintendo DS, game code
`AGYE`.

The port is in progress. Entries below are the decisions already taken;
entries are added as each part of the game is ported, and the ones marked
"to be listed" are filled in when their numbers exist.

## Content

- **The fifth case is not included.** "Rise from the Ashes" was written for
  the DS release and leans on its touch screen, microphone and 3D evidence
  viewer. The port is the four cases of the 2001 original, with the DS
  release's English script. Features only the fifth case uses are not
  ported.
- **English only.** The USA ROM also carries the Japanese script; the port
  does not.

## Screen

- **One screen.** The DS top screen is drawn pixel for pixel, unscaled, in
  lines 0-191 of the Loopy's 256x224 display.
- **The status strip.** Lines 192-223 are a status strip that does not exist
  in the original. It shows only what the DS touch screen's functions
  expose in the current mode (button hints, the court record tab, the
  penalty state), and nothing else. (Decided 2026-09-20. The alternative,
  centring the view with blank borders, left the spare lines unused.)
- **The touch screen's functions** -- advancing text, the court record,
  choices, press and present, the investigation menu, examining a scene --
  are overlaid on the view and driven from the pad, the way the Game Boy
  Advance original did them on its single screen. Each merged function gets
  its own entry here as it is ported.
- **Colour.** The Loopy shows 256 colours at once, shared between the
  background, the characters and the interface. Art that cannot keep its
  exact colours within that is re-quantised per asset; the affected assets
  are to be listed here.

## Input

- **No touch screen.** Everything is on the pad. The mapping table is to be
  listed here once the original's input handling is documented.
- **No microphone.** The Loopy has none. The DS release listens for three
  shouted words, and at every one of the five places it does, a button
  does the same thing -- at the cross-examination press, L; elsewhere, A,
  with L or R choosing which word is expected. So the port keeps the
  buttons and loses only the shouting. (The fifth case's other use of the
  microphone, blowing powder off the touch screen, goes with the fifth
  case.)

## Sound

- **No sampled sound.** The Loopy's sound chip is a MIDI wavetable synth
  with no sample playback, so the voice clips ("Objection!" and the others),
  the sampled effects and the text blips are played as short phrases on the
  synth instead.
- **Music** is the original's own sequences, converted note for note, then
  reduced to what the synth has: three music channels with Casio's preset
  instruments, no note velocity, no channel volume or pan, and a program
  change that silences its channel for about 6 ms. A song's three
  most-played instruments take the three channels. Fades thin the notes
  out rather than ramping the volume, which the synth cannot do.

## Cartridge

- **Asset reductions for the 4 MB cartridge.** The game is recompressed to
  fit the Loopy's 4 MB cartridge window. Any reduction beyond lossless
  compression is to be listed here, asset by asset.
- **Loading pauses.** Where unpacking a scene takes longer than the
  original's own transition, the extra pause is to be listed here with its
  length as measured on the console.

## Saving

- One save in the cartridge's 8 KB battery-backed RAM. The format differs
  from the DS's; what is saved does not.

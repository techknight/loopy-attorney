# What differs from the Nintendo DS original

Anything not listed here is meant to be the original's behaviour; if you
find something that differs, it is a bug and worth reporting. Each entry
names the reason and, where one exists, the build switch that changes it.
The reference is Phoenix Wright: Ace Attorney (USA), Nintendo DS, game code
`AGYE`.

One entry still waits for its numbers, the loading pauses under
**Cartridge**, which are to be measured on the console; it says so where
it stands.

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
- **The second screen's picture.** Sub-command 71 puts a picture on the
  DS's bottom screen behind the touch controls (case 1 asks for picture
  0x94, twice). The port has no second screen, so the picture is not
  shown at all; nothing else about the moment changes. (No switch.)
- **The interface sprites' colours.** The testimony's marker, the
  cross-examination's arrows, the verdict's confetti and the script's own
  sprites (opcode 39) are drawn from the game's own art, but in the
  nearest colours the live palette has rather than in their own sixteen:
  the port's palette is one 256-entry table shared by the scene, the
  characters and the text, and the confetti alone wants four palettes
  at once over a scene with the judge in it. Each sprite palette is
  matched colour by colour against the palette as the scene left it
  (`platform/lp_sprite.c`), so the arrows and the marker come out exact
  and the confetti comes out close. (No switch.)
- **The benches under the answer banner.** When a choice's banner rises,
  the DS darkens the scene, the character and the benches' own sixteen
  colours (`sub_0201BC30`). The port's benches have no sixteen colours of
  their own to darken: they are drawn in the nearest of the picture's own
  colours, so they darken with the picture, by the picture's nearest
  colours rather than their own. Doing it the DS's way would mean giving
  the benches a palette bank of their own, which the picture, the
  characters and the text already share between them. (No switch.)
- **The status strip.** Lines 192-223 are a status strip that does not exist
  in the original. It shows only what the DS touch screen's functions
  expose in the current mode, as button hints, and nothing else. (No
  switch. The alternative,
  centring the view with blank borders, would leave the spare lines
  unused.)

  **What it shows:** the pad
  buttons the game is offering *at that moment*, labelled in the game's
  own font -- `A Next`, `R Record`, `S Menu`. Which labels appear is decided by the original's
  own tests, so the strip never offers a control the DS would not: the
  wait opcode's flag for A, and game state 3's own two tests for the
  other two. A control that is not on offer is not drawn at all rather
  than drawn greyed.

  Why labels at all: the DS teaches its controls by showing them on the
  touch screen, and a port without one has to teach them somehow. (No
  switch.)

  **The penalty marks are where the DS has them**, at the top right of
  the picture (x 176-255, y 16-31), in the same colours as near as the
  shared palette has them. The one being taken away plays its ten frames
  but does not turn, which the DS does through an affine sprite. (No
  switch.)
- **The screen shake moves the whole screen, up and down only.** Opcode
  27 shudders the screen by up to 1, 3 or 7 pixels in both axes, a fresh
  offset every frame. The port takes the original's own sizes, timing
  and random offsets, and applies the vertical one through the bitmap
  layer's scroll register, which costs nothing. The horizontal one is
  left out on purpose: the user tried both on the console and judged the
  shake better up and down only (perf54; the register for columns is
  there, and `LP_SHAKE_SIDEWAYS=1` in platform/lp_scene.c puts it back).
  The shift moves the whole display, the status strip with the
  view (the DS's touch screen, which the strip stands for, does not
  shake), and what is pushed past one edge comes round at the other: a
  few lines of strip blue over the picture's top edge, for the frames of
  a shake, in the overscan on most sets. The DS jitters each layer on
  its own (the dialogue box's layer takes the horizontal offset as its
  vertical one); the port's one offset moves them all together. What the
  DS's shake also does, the port does: the layers' offsets are held where
  they were when it began, so a box sliding or a drift under it stands
  still and snaps on at its end. (No switch.)
- **The character is hidden while the Move screen is up.** On the DS the
  character stays on the top screen while Move's plates and thumbnail
  are on the touch screen. The port's Move screen needs all four object
  palette banks (the labels, the cursor frame, the thumbnail and the
  highlighted label's gold), so the character gets none and is not
  drawn until Move closes; the Talk screen keeps one bank for it. (No
  switch.)
- **The second screen's fade is counted, not shown.** The DS fades its
  two screens separately, and much of the game waits for the second
  screen's fade before going on: the menus' plates, the court record's
  Check, the cross-examination's card, game state 12. The port has one
  screen, so nothing shows that fade, but it keeps its count frame for
  frame and every one of those waits lasts as long as the DS's. Where
  the save screens and the record's Check fade the DS's touch screen,
  the port fades its own view with it, since that is where those
  screens are. The status
  strip shares the view's palette, so it fades and flashes with the
  view: a white flash whitens the strip too.
- **The touch screen's functions** -- advancing text, the court record,
  choices, press and present, the investigation menu, examining a scene --
  are overlaid on the view and driven from the pad, the way the Game Boy
  Advance original did them on its single screen. Each merged function has
  its own entry below.
- **The court record takes the whole view.** On the DS the record is
  the touch screen's, two screens of it, with the scene still on the
  top screen behind them: **the list** -- the tab plates across the
  top, the item's name on a bar, the page's icons on an eight-slot
  grid at (34, 62) .. (178, 110), 44 square, the page arrows beside it
  and Back at the bottom -- and **the detail** an item opens into, its
  icon, name and description with Check and Present beside Back. The
  port gives the record the **whole 256x192 view** while it is open
  and brings the scene back after it. The list is drawn at the touch
  screen's own coordinates (the touch screen is 192 lines tall, the
  same as the view), on the touch screen's own art: the courthouse
  picture under it, the wooden shelf, the name bar, the red side bars,
  the title, the plates and the grey frame round them, and on the
  detail the band, rails, desk and frames -- all from the ROM, in the
  DS's layout (tools/aa_record_art.py). The detail is the DS's touch
  screen too: the icon in its frame, the name on the panel's bar, the
  note on its green, and the item's long description on the desk,
  which the DS keeps as a picture of text and the port as the text,
  drawn in the same font to the same pixels. The plates are pictures
  here; the keys are the strip's, as everywhere (below).

  **The stripes are on the picture only.** The DS lays faint lines
  over the whole touch screen, its 3D furniture included; the port
  lightens every fourth line of the courthouse picture alone, four
  steps where the DS's are three and a half (the Loopy's colours are
  whole steps). Its colours are the scene's objects' while the record
  is up, since no object shows; the room's picture is loaded again
  when the record goes, which is a short pause the DS has not got.
  (No switch.)

  What the DS keeps on its top screen while the record is up -- the
  text box and its line, the name tag, the item icon window, the
  interface sprites -- waits **under** the record here, and comes back
  as it was when the record goes. In a testimony the DS's R
  (`state6_sub1`, 0x0202E4FC) leaves the box and the statement up on the
  top screen; here they would have covered the grid's second row.

  **The cursor frame does not travel.** On the DS it eases from the
  chosen slot to the detail as an item opens, back again when the
  detail closes, and to the middle as the record leaves to present. On
  the touch screen that reads as part of the record's motion; drawn
  over the whole view it read as the cursor dancing across the screen.
  So it goes the moment an item is chosen and comes back once the list
  waits again, on its slot. (No switch.)

  The 32-line strip is the screens' controls, as everywhere else: the
  DS's plates are its words, on the keys the plates' own rows name.
  `Back` is B; the plate at (176, 0) that names the *other* list --
  "Profiles" on the evidence, "Evidence" on the profiles -- is R;
  `Present` at (88, 0) is the DS's X, which the Loopy has not got, so
  **C**; `Check` at (176, 160) is A on the detail. A on the list opens
  the item, which the original does with no plate at all
  (`state7_sub1` hands over on A with the stylus off the screen). The
  list on show is named by the record's own tab, as on the DS, and not
  again on the strip. (No switch; the C-for-X mapping is the port's.)

  **How it leaves is the original's:** the list's own mode
  2 puts the interrupted game state back whole on Back or B, and pops
  itself off the touch screen's stack over seven frames of its plates
  dropping. In Present mode the DS's pad B is gated off and the Back
  *plate* is the way out; the port's B stands for that plate there.
  The detail's B and Back plate pop to the list, which comes back over
  its own slide.

  **The Check** (the detail's mode 4, `sub_020905B8`):
  twelve items of cases 1-4 open a full-screen picture from the table
  at 0x020B1390 on A -- a report, a photograph, the pages of a phone's
  call log -- and the paged ones turn on A and the directions, wrapping
  at either end, with the DS's second-screen arrow bobbing beside them.
  On the DS that picture takes the touch screen; here it takes the
  view, with the scene's cast off it, and the room comes back when B
  or the Back plate takes it down. The DS fades its touch screen out
  and in round it (`sub_02017AA8`), and the view fades with it: the
  detail to black, the picture in, and the same on the way back. The
  DS leaves the touch screen's second background and its sprites (the
  page arrow) out of those fades; the port's fade is its palette's, so
  it takes in everything, the strip as well. Six pictures the
  pages need are in the pack for this alone (tools/aa_census.py,
  `check_pictures`). The fifth case's models (kinds 1 and 2, touch
  state `0D`) are not ported.

  **The "added to the Court Record" pop-up** (game state 8):
  on the DS the item's panel -- the detail's own panel and blocks --
  slides in from the right across the **top** screen over the scene,
  twelve pixels a frame from x 0x110 to x 8, while the text box says
  what was added and the touch screen shows the record's list with the
  new item's slot blinking (the list's forced show), which any key ends
  (then the panel slides on out to the left, fourteen a frame). The
  port draws the top screen as it is, at the x the original slides,
  and does not draw the list: its one function is the key, and the
  strip says `A Next`. Its colours take two of the four banks the
  scene's objects share: the icon's sixteen in one, and the panel's,
  the name's and the description's together in the other, which they
  fit with the DS's colours unchanged. An item whose colours did not
  fit would fall back to four banks at the top of the palette (entries
  192-255), borrowing a rich picture's last colours for the pop-up's
  frames. The music duck and the timings are the original's.
- **The trial's touch screen draws no portrait.** Under a courtroom
  message the DS's touch screen shows a copy of the text box and the
  speaker's portrait with four strips of eyes (touch state `02`'s modes
  6 and 8-15, the same table the cross-examination's card uses). The
  port has the speaker in the view already; the machine behind that
  screen -- what each of the script's requests opens, and how each
  screen comes back -- is transcribed (src/aa_touch_trial.c), and the
  portrait's phases pass without a second screen to fade. The shout
  plate of its mode 7 is taken by A, the button every shout has beside
  the microphone.
- **The cross-examination's touch screen draws nothing.** Under a
  testimony the DS's touch screen shows its own "Cross-Examination"
  title, then a tap panel while each statement types, then two plates
  for the previous and next statement (touch state `04`,
  src/aa_touch_xe.c). The port keeps the machine -- its title's timing
  is interlocked with the top screen's card, its plates are what the
  next-statement and previous-statement requests land on -- and draws
  none of it: the pad's A and B are the plates, L presses, R presents,
  and the two arrows at the top screen's foot are the original's own
  (OAM 34 and 35). The DS's Y, held under a cross-examination, swaps
  the plates for a second layout (`0x15`); the Loopy's pad has no Y and
  the plates stay as they are.
- **The evidence examine is in the view.** When the court asks for a
  spot on a picture (opcodes 3E and 3F, touch state `0E`,
  src/aa_touch_xexam.c) the DS's top screen shows a desaturated shot of
  the bench (picture `0x70`) with the examined picture sliding up over
  it and a cursor sprite, and the touch screen the picture with the
  cursor the pen moves and the Check plate. The Loopy shows the examined
  picture with the Examine cursor, moved by the pad three a frame as the
  original's own pad handling does, and the strip's `C Check` (C for
  the DS's X); the machine's timing -- the slide, the banner, the
  closing box, the flash -- is the original's, drawn where the port has
  the piece and not otherwise. The bench is not shown, and neither is
  the "Select area via Touch Screen" banner with its two arrows: on one
  screen they point at nothing, so the dialogue box stays where it is
  (the banner's count still runs, so the timing is the DS's), and the
  line stays up through the slides the DS hides it for. L pans a
  wide picture, as on the DS. (Switch: `XX_TOUCH_PROMPT` in
  src/aa_touch_xexam.c, 0.)
- **The choice screen is in the view, and its arrows are gone.** The DS
  puts the question text and the 256x24 "Select your answer" bar on the
  top screen -- the bar sliding up out of the bottom edge into lines
  168-192 as the text rises 24 lines -- and the two or three answers,
  256x32 each, on the touch screen at y 57/119 or y 44/88/132. Two
  16x16 arrows at either end of the bar (x 8-24 and x 240-256) bob
  downward and clip off the bottom edge of the screen, pointing at the
  panel below.

  The port puts the answers in the view above the bar, in the original's
  own art at full width. **The whole view is spoken for**, because the
  box stays up (below):

      8-71     the dialogue box, the question and nameplate inside it
      72-168   the answers
      168-192  "Select your answer"

  So the answers are at **y 72 and 136** for a two-answer choice and
  **y 72, 104 and 136** for a three-answer one, 32 apart where the DS is
  44; neither count keeps the original's own y, because 57 is inside the
  risen box. The box and its text rise 120 lines rather than 24, so the
  rise has a speed of its own -- five lines a frame over the bar's own 24
  frames. The bar's position, the dimming of the scene, and the
  blink-and-slide of the chosen answer are the original's, frame for
  frame. Cases 1-4 hold 163 choices, 107 of two answers and 56 of three.

  **The arrows are not drawn** -- object `0x46` is never created. They
  exist on the DS to move the eye between two panels; with the answers in
  the same view they would point at something already in front of the
  player. (No switch.)

  **Leaving a choice for the court record or the Start question.** A
  player can open either while the answers wait. The DS slides its answer
  plates off the touch screen, 16 lines a frame, before the record comes
  up, and back down at the same speed when it closes. For the question
  it does not slide them, and puts them back once its fades end. The port
  keeps both machines and their frame counts (`src/aa_touch_choice.c`),
  but its answers are in the view, where the record and the question
  already cover everything. So the answers are **not drawn while they
  are away**, and appear again on the frame the plates would have
  reached their rows.

  **The chosen answer is gold, which is the original's own mark.** Every
  answer block carries five palettes and the selection draws in palette
  1; there is no cursor sprite and no extra art. The port does the same.
  What this costs is a fourth palette bank, and so a background has 176
  colours rather than 192 -- see **Colour** below.

  **The dialogue box rises with the question.** The DS keeps the box up
  through a choice -- opcode 65 clears display flag 0x2000, which is the
  window *registers* and not the box -- risen 24 lines, with the
  question inside it and the speaker's nameplate on it. The port keeps
  it too, and raises it **120** lines instead of 24 so the answers have
  the middle of the view: the box lands at 8-71 and the question at 14,
  six lines inside its top, which is its own relationship to the box on
  the DS. What is lost is the answers' original y, above.

  Keeping the box keeps the nameplate, which is the difference between
  the judge asking and Phoenix thinking to himself. (No switch.)
- **Colour.** The Loopy shows 256 colours at once, shared between the
  background, the characters and the interface; a background gets 176 of
  them (the next entry says why). **53 of the 55 eight-bit pictures**
  cases 1-4 show use more (193 to 224 colours each, in the DS's own
  five-bit steps) and are re-quantised by a weighted median cut when the
  ROM is built (`tools/aa_pack_util.py`, `bake` and `PICTURE_COLOURS`):

  | Colours | Pictures |
  |---|---|
  | 176 | `0x00`-`0x02`, `0x07`-`0x0C`, `0x11`-`0x16`, `0x18`-`0x1A`, `0x1E`-`0x20`, `0x22`-`0x28`, `0x2C`, `0x3A`-`0x3C`, `0x3F`, `0x46`-`0x49`, `0x4D`-`0x50`, `0x55`, `0x59`, `0x5D`, `0x5F`-`0x61`, `0x68`, `0x69`, `0x6C`, `0x6F`, `0x74` |
  | 144 | `0x06`, the courtroom seen from the back (below) |

  The closing card at each case's end, the game's logo over black (208
  colours), is re-quantised to 176 the same way (`bake_card`). The other
  two eight-bit pictures already fit and keep their colours, as do the
  four-bit backgrounds, the characters and the items; the Move screen's
  thumbnails are sixteen (**Cartridge**, below); the interface sprites
  take the nearest live colours (above). (No switch.)
- **Backgrounds have 176 colours, not 224.** The DS gives its bitmap, its
  tile layers and its sprites separate palettes; the Loopy has **one** of
  256 entries for all of them. The parts do not fit it: a background as the
  DS stores it uses 224 entries, the text and its window 16, and every
  character or object on screen 16 more. So each background is re-quantised
  by median cut -- in the five-bit colour space the hardware itself has --
  and the entries that frees become palette banks, which is what lets an
  object stand beside a character instead of vanishing.

      0..15    the text, the dialogue box and its name tags
      16..79   four banks for the characters and objects
      80..255  the background

  Four banks, because a choice puts four things on screen that each
  want sixteen colours: the character, the answers' plain palette, the
  answers' gold one, and the "Select your answer" bar, whose art resolves
  to eleven colours of its own. With three banks the bar could not be
  drawn at all.

  The banks are handed out each frame: the character first, then the
  other objects, then a **second palette** to any of them whose frame
  uses two (112 of the game's 5,035 frames do -- Larry's heated face,
  whose cheek marks are in the second), and a gavel's burst or an
  overlay takes one while it is up. When there are not enough, an object
  that gets none is not drawn, and a piece whose second palette gets none
  is drawn in its object's first -- the wrong colours, but in place.
  Two objects drawn from the same art share a bank, since their colours
  are the same.

  **One picture has 144**: the courtroom seen from the back (picture 6),
  which the trial cuts to with its people on it as objects -- the judge,
  Phoenix, Mia, Payne, Larry and the two galleries, in six palettes. At
  144 colours the two banks above it (entries 224-255) are the objects'
  too, and every figure shows; at 176 one or three would be missing. Any
  picture that leaves entries free at the top lends its objects up to
  two banks there, except under the court record and the pop-up, which
  lay their own palettes in that range.

  What you see: nothing, as far as can be measured. A colour moves by at
  most 8 steps of 31 in the sum of its three channels, and on average by a
  small fraction of that; five backgrounds at 224, 208, 192 and 176
  colours side by side are not tellable apart. It also makes the cartridge
  smaller -- **42 KB** at 192 and **20 KB** more at 176 -- because a
  picture with fewer colours compresses better. (No switch.)
- **The gavel's flash is a checkerboard, and does not fade.** When the
  judge's gavel lands, a full-screen radial burst goes over the scene
  (203 times in cases 1-4, every one over the gavel's glow and hammer).
  The DS **alpha-blends** it: its layer at full weight plus the scene at
  15/16, clamped -- so the dark spokes barely show, the light ones clip
  toward white, and the burst's teal is not drawn at all.

  Two indexed pixels cannot be added on this hardware: the sum is not a
  palette index. Working out the nearest colours as the game ran held
  the first blow for a fifth of a second on the emulator, which the user
  judged not good enough. So the port draws each spoke on every other
  pixel, in its own greys, and leaves the rest to the scene: on a
  television the two blend into a see-through spoke, at the cost of the
  plain draw. The DS then fades the burst out over 24 frames; the port
  leaves it whole until it goes. (No switch.)
- **A character's fade is a cut at its midpoint.** The script fades a
  character in or out over a few frames (opcode 31), and the DS blends
  it with the scene from nothing to whole or back. The port has no
  blend for an indexed character drawn into the frame, so it rounds:
  the character is drawn whole from half weight up and not at all below
  it. An entrance appears halfway through its fade and an exit goes
  halfway through, where the DS's character is half seen. Drawn whole
  from the fade's first frame, a character faded in and replaced before
  the blend had risen flashed up for a frame, as Will Powers did over
  the visitor room's counter. And while an item's icon is up with no
  screen fade running, the DS's window leaves its top 96 lines
  unblended (WIN0 lines 0-95, the context's +0x39B): a character fading
  then is whole above that line and fading below it. The port cuts the
  whole character at once. (platform/lp_anim.c, FadedOut; no switch.)
- **The dialogue box is opaque.** On the DS the box's layer is blended
  with what lies under it: the blend control every fade leaves behind
  (`0x1D42`, alpha `0x071F`; `sub_02016F04`) adds seven sixteenths of
  the scene to the box's dark blue, so the benches and a character's
  hands show faintly through it. The Loopy composites the box into a
  palette-indexed bitmap with no blending of its own, and a blended box
  would need a palette entry for every scene colour it covers; the port
  draws the box solid. One thing goes with it: the sprites the DS puts
  *under* the box (OBJ priority 3 -- opcode 65's witness stand at
  Sahwit's breakdown -- and the script's own sprites at priority 2,
  below the box's BG1 at 1: the floor plan's markers) are drawn under
  it here too, and so are hidden where the DS would show them dimly.
  Two see-through boxes were tried on the console and
  dropped. A mid-frame palette swap was thrown late by the frame copy's
  DMA bursts, leaving snow. The VDP's two-screen blend needed more tile
  uploads than a blank holds, also leaving snow, and it slowed every
  talking scene. Patterns of the box's colour over the scene (single
  pixels, every other row, three or four rows in five) were tried after
  them and dropped too: on a television they made the text hard to read
  and looked worse than the solid box. In their place, the peek, below.
- **Hold Down to hide the dialogue box.** The port's own. While
  the box is up and nothing is open over it, holding Down hides the
  box, its name tag, its arrow and its line, and shows the scene whole:
  the floor plan's window and the shards in case 2, or a witness's
  hands. The strip offers it as "Down Hide", and while the box is
  hidden as "Down+S Print" (Start then prints the scene as a sticker,
  below). While the box is hidden no other key reaches the game, held
  or pressed, and the strip offers no other: the story cannot be moved
  on unseen (the user found a cross-examination that would no longer
  advance after A was pressed with Down held). Once Down has hidden the
  box, the keys stay held back until Down is let go. A mouse click on
  "Down" turns the hide on, a click on "+S Print" prints, and any other
  key or click only turns it off. It stands in for the DS's see-through
  box (above), whose dim view of the scene the player gets on demand
  instead.
  In the trial's evidence examine ("Show the judge where the murder
  took place!") the directions move the cursor, so there **B** hides
  the prompt's box and B again brings it back; the strip offers "B
  Hide" or "B Show". On the DS the prompt is on the top screen and the
  picture to point at on the touch screen, so nothing covers it there.
  (platform/lp_window.c, LP_WindowPeek; platform/lp_game.c,
  XexamWaiting; no switch.)
- **Stickers.** The port's own (the user's design): the Loopy prints
  stickers, and the DS has nothing like it. With the box hidden (above),
  Down and Start prints the scene's picture -- what the view shows, the
  box, the strip and the pointer left out -- centred on the sticker
  with a band of the background's colour above and below. On an item's
  or a profile's page in the court record, "S Print" on the strip prints
  its picture at three times its size, centred the same way. The strip
  says "Printing..." for the print's seconds, and says so when there is
  no sticker cassette in or the print fails. (platform/lp_game.c,
  LP_GamePrint; platform/lp_print.c, the BIOS's print; no switch.)
- **Nothing of the scene is drawn over a Check.** The DS puts an
  item's Check pages (a document, Maya's phone record) on the touch
  screen while the top screen keeps the scene, the box and the line
  being said. The port shows the Check in the view, so it hides the
  scene's layers -- characters, box, line, icon, interface sprites --
  while a Check is up, and keeps only the page arrow. (No switch.)
- **The Talk tick is half size.** The DS marks a topic already talked
  about with a red tick at the left end of its plate (art kind 0x6B,
  32 x 32). On a TV the DS's size looked huge (the user, perf24), so
  the port draws it at half size: the white outline taken off, the red
  shrunk two to one, and a new one-pixel white outline round it, with
  the bottom of its V at the plate's top-left corner
  (tools/aa_talk_mark_gen.py; chosen from mock-ups,
  screenshots/m12/mock-talk-tick*). (No switch.)
- **The character is hidden while Examine is up.** On the DS the
  room's picture slides to the touch screen for the cursor, with no
  character on it, while the top screen keeps the character, dimmed;
  during a description the empty room slides back over the top screen
  and the character is not seen; Back brightens it again
  (screenshots: ref-ds-q-exam-*.png). The port's view is the cursor's
  copy, so the character is hidden from Examine's entry until Back,
  when it is shown again. (No switch.)
- **Case 3's opening drifts as on the DS, at the console's frame rate.**
  The two pictures of the Steel Samurai's moonlit duel (0x4A and 0x4B)
  are built by a set-up of their own (`sub_0201E360`): the moon on the
  sky on BG3, which rises a pixel every forty frames, and a layer of
  grass on BG2 in front, which slides sideways a pixel a frame (one way
  for 0x4A, the other for 0x4B) round a map twice the screen's width.
  The port does the same: the moon's picture is viewed at the DS's
  offset, and the grass is drawn over it at its own offset every frame
  (platform/lp_layer2.c). Redrawing the grass's rows every frame costs
  about what a pan does, so on the console the slide may run at half
  the DS's rate while the logic keeps the DS's clock. (Decision D31; no
  switch.)

## Input

- **No touch screen.** Everything is on the pad. The DS's buttons are the
  Loopy's own, but for one; what the touch screen's plates did, a
  button does, and the status strip names it at the moment the game
  offers it.

  | Loopy | DS | What it does |
  |---|---|---|
  | A | A | read on; take the highlighted answer, place or topic; examine at the cursor; the next statement of a testimony |
  | B | B | back; close the court record; the statement before; in the trial's evidence examine, hide or show the prompt (the port's own) |
  | C | X | present the item under the record's cursor |
  | L | L | press a statement ("Hold it!") |
  | R | R | open the court record; present during a testimony; switch between Evidence and Profiles |
  | Start | Start | the menu; with the box hidden, or on an item's page in the court record, print a sticker (the port's own) |
  | the directions | the directions | move the highlight, the record's cursor and the Examine cursor; Left and Right also step through a testimony and the record's items; Down held during dialogue hides the box (the port's own) |
  | D | -- | not used |

  The mouse, when it is the one on the port, is described below.

  The plates the touch screen showed -- the investigation's Examine,
  Move, Talk and Present, the court record's Back, Present and
  Profiles, the testimony's arrows, Press and Present -- are the
  strip's words beside these keys. (No switch.)
- **No microphone.** The Loopy has none. The DS release listens for three
  shouted words, and at every one of the five places it does, a button
  does the same thing -- at the cross-examination press, L; elsewhere, A,
  with L or R choosing which word is expected. So the port keeps the
  buttons and loses only the shouting. (The fifth case's other use of the
  microphone, blowing powder off the touch screen, goes with the fifth
  case.)
- **The rooms that pan.** Eight investigation rooms are wider than
  the screen and the DS slides the view across them on **L**, six
  pixels a frame between two rest positions (game state 4's `[1]` and
  `[3]`), and from a `<- ->` plate on the touch screen. The Loopy pad's
  L does the same, and the strip names it ("L Pan") in such a room, on
  the command menu and in Examine; the mouse clicks that word. The pan itself -- its
  speed and where it rests -- is the original's. (No switch.)
- **The XN-110 mouse plays the whole game.** The DS's
  stylus has no one counterpart, so the mouse stands for the pad's keys
  and the game cannot tell the two apart. The pointer is an arrow over
  everything. A left click on a word of the strip presses that word's
  key ("A Next", "R Record", "L Press", "S Menu" ...); on a list item
  -- an answer, a Move or Talk row, the command menu's words, the
  title's words, Yes and No -- it moves that list's own cursor there
  with its own keys and takes it; on a court-record slot it moves the
  cursor, and on the slot already chosen it opens the item; the page
  arrows turn the page. The court record's own plates in the view --
  Back, Profiles or Evidence, Present, Check -- press their keys, an
  item's arrows step to the next item, and a click on a paged Check's
  picture turns its page. In Examine and in the trial's evidence examine
  the cursor follows the pointer, and a click examines or checks there.
  The arrow is moved every field from the clock's interrupt, so it stays
  smooth while a frame of the game takes several fields to draw.
  A left click anywhere else is A; the right button is B, held as held
  (the skip). Both buttons held at power-on are the erase prompt's B
  and R. Plugged in, the mouse needs the controller scan set to the
  mouse alone (with both scanned the XN-110's counters do not count,
  measured on a console by loopy-maniac), and the port switches it as
  the mouse comes and goes. (No switch: the pad works whenever it is
  the one on the port.)
- **The investigation's command menu is a strip row.** The DS offers
  Examine / Move / Talk / Present as four plates on the touch screen
  (touch state `05` mode 4), moved by the pad's directions and opened
  by A there too. The port puts the four words on the status strip,
  the highlighted one bright, a plate the room has no use for left
  out -- the same cursor, the same two-or-four rule
  (`character_shown`). The plates' own art is not drawn. **Left and
  Right step along the row**, round at its ends, where the DS's flip
  the column of its two-by-two square (Move to Examine, Talk to
  Present); **Up and Down do nothing**, where the DS's move to the
  other row of the square: a row has no other row, and a jump of two
  words under Up read as a fault on the console. (No switch.)
- **Start is not lost as a screen settles.** When the dialogue's panel,
  the command panel or Examine comes back (touch states `0A` mode 1,
  `05` mode 1, `06` mode 6), the DS clears any pending request once the
  plates settle (0x020506F8 in `0A`). The
  port keeps the Start menu's request (`0x22`) through those clears:
  the busy byte can run out a frame before the plates settle, a Start
  taken in that frame asks for the menu, and the DS's clear then lost
  it -- the question never came and the game stood still (the suspend
  route, case 2). Why the port's frames allow it where the DS's do not
  is not yet found. (No switch.)
- **The Examine cursor is drawn on the Loopy's layers.** The DS draws
  it as twenty-seven sprites; the Loopy's per-scanline sprite budget
  cannot carry the horizontal line, so that line is a BG0 row and the
  box and the vertical line are eleven sprites. The art, the offsets,
  the pulse and the clamps are the original's.

## Sound

- **No sampled sound.** The Loopy's sound chip is a MIDI wavetable synth
  with no sample playback, so the voice clips ("Objection!" and the others),
  the sampled effects and the text blips are played as short phrases on the
  synth instead.
- **Music** is the original's own sequences, converted note for note
  (`tools/aa_seq.py` follows the SSEQ, `tools/aa_audio.py` bakes it), then
  reduced to what the synth has: three music channels with Casio's preset
  instruments, no note velocity, no channel volume, expression or pan,
  and a program change that silences its channel for about 6 ms. Every
  note's wave (the DS's square-wave generator for most of the score, its
  noise generator, the sampled instruments and drums) is mapped to one
  of seven presets by `assets/audio/instruments.toml`, by class with a
  reason each; a song's three most-played presets take the three
  channels; a fourth part of the same family (a sustained voice, a
  struck or plucked one, a bass) plays on a kept preset's channel with
  its timbre borrowed, and the rest is dropped -- mostly a fourth drum
  part -- and reported by `tools/aa_audio.py --report`. In five songs
  that rule keeps the drum kit and drops the bass; chosen by ear song by
  song, track 07 keeps its bass instead and the other four their kit.
  Over a channel's polyphony the oldest note is released early. (No
  switch.)
- **Two volumes, sounding and muted; fades thin; fade-ins do not
  exist.** The DS ramps the player's volume (opcode 47, the fade-outs
  of opcode 22, the ducks under a cross-examination's statements, and
  every track starts from silence and ramps up over the script's fade);
  the synth has no channel volume. So a fade-out thins the notes over
  the same time and ends **muted**: the song plays on silently and keeps
  its place, as the DS's does at volume 0, and a ramp back up to half or
  more brings it in where it has got to. A duck to less than half (0x2A)
  leaves the music as it was, sounding or muted. A track starts at full
  strength from its first note. A pause (opcode 23) releases every note
  and resumes from the same event. (No switch.)
- **The songs' own dynamics decide which notes play.** The DS's
  sequences shape their music with each part's volume and expression and
  each note's velocity -- a held note dying away, a part fading out at a
  song's end (the opening's, over its last three seconds), a quiet echo
  under the tune. The synth plays every note at one level, so the level
  the DS would give a note decides whether it plays at all, against the
  song's own typical note: one 30 dB or more under it is not played (on
  the DS it is barely heard, and here it would be as loud as the melody
  and take a voice from it); a note still sounding when its part fades
  that far is released there; and while a part is fading and 12 dB
  down, only the top note of a chord plays -- the same thinning the
  script's fades get, applied where the music composes its own.
  (No switch.)
- **Stopping an effect stops the channel.** The DS stops one effect by
  its id (opcode 06 with the flag clear); the synth plays one gesture at
  a time on its channel, so the port silences the channel when the id is
  the effect last started, and does nothing otherwise. (No switch.)
- **Effects and voice clips are designed, not sampled.** Each of the 56
  effects cases 1-4 fire, the six English voice clips among them, is a
  phrase of one to three notes in `assets/audio/sfx.toml`, drawn from
  the original wave's measured length, attack, pitch and brightness,
  with the reasoning beside each. Effect 0x6F has no sequence in the
  original either and stays silent (no gavel in cases 1-4 asks for it).
  Every one fired by a character's own animation was checked by ear
  against the DS (all right), and those the user chose between are
  below.
- **One effect at a time, blips included.** The DS plays its effects on
  several players at once; the synth's effects share one channel, and a
  gesture in flight keeps it for its length: the text's typing blips
  are not played under a scene's opening effect (about the first
  second of a line after 0x0E or 0x11), and an effect started over
  another silences the first. (No switch.)
- **The gavel, the shouts, the desk slam, the murmur, the penalty and
  the confetti pause the music.**
  On the DS they are samples played over the music. One channel is too
  thin for them, so each has a second design across all four of the
  synth's channels (`assets/audio/sfx.toml`, `[big]`): every blow of
  the gavel, the six voice clips ("Objection!" from each of the four
  lawyers, "Hold it!", "Take that!"), the thud of a desk slam (0x43),
  the gallery's murmur (0x3D), the penalty's buzz (0x4C) and the
  confetti after "Not Guilty" (0x66). Four of them were chosen by ear on
  the console instead of drawn from the wave: the thud, the verdict's
  slam, "Take that!" (two stabs, for the shout's two words, rather than
  the clip's contour) and the low drone below. **Every desk slam is the
  thud:** the DS has a second sample (0x46) for a desk slammed in a
  character's own animation -- Phoenix's slam fires it from the frame
  his hands land, as do two other characters' slams -- and the port plays the
  thud's design for it too (the user's request: Phoenix's slam drawn
  from that sample read as "a little ding"). The thud is one sample on the DS
  for every line the script punches with a flash and a shake, so the
  music pauses for about 0.4 seconds at each of those as well, not only
  at a slam.
  While one plays, the music is **paused in place** and then resumed
  from the same note on its own instruments. A track the game starts
  meanwhile starts when the effect ends, so it comes up to two seconds
  late. A gavel blow holds the music for about half a second, longer than
  the gap between the triple gavel's blows, so the three share one
  pause and the music never comes back between them. The confetti's
  sound runs in two parts, four seconds, as long as the confetti
  falls. The murmur leaves the effects channel free, so the text keeps its blips
  under it. The two long ambiences (0x3F, the courtroom's, and 0x61,
  SE037; 106 seconds each on the DS) play on the music's channels
  while no music sounds: the murmur looped, and a low organ chord held
(the DS's pad, as low as it sounds there, barely sounds on the Loopy's
synth and dies). They
  stop when the game makes music sound again or stops the effect. Over
  music they play once with the music paused, like the rest. (Decision
  D28. No switch; the one-channel designs remain as the fall-back.)
- **A shout from the court record waits for the room.** On the DS the
  record is on the touch screen, so presenting from it puts "Take That!"
  or "Objection!" on the top screen and starts its voice in the same
  frame. The port's record has the whole view, and the room's picture
  has to come back before the shout can be drawn over it: on the
  console long enough for "Take that!" to finish before it showed. So a
  shout started while the record has the view starts on the frame the
  room comes back instead. (No switch.)

## Cartridge

- **Asset reductions for the 4 MB cartridge.** The game is recompressed to
  fit the Loopy's 4 MB cartridge window. Any reduction beyond lossless
  compression is listed here, asset by asset. There are three, and no
  content is cut: every scene, line and piece of music the four cases use
  is present.
- **The Move screen's thumbnails are 16 colours, not 256.** The
  investigation's Move screen shows a 128x128 photograph of each place you
  can travel to. In the original each is an 8-bit picture with a
  256-colour palette of its own. They are re-quantised to sixteen colours
  and stored at 4 bits a pixel -- about 71% smaller than the originals
  (`tools/aa_budget.py` has the bytes), because the flatter
  images compress better and a sixteen-colour palette is 32 bytes where
  a 256-colour one is 512. The sixteen are chosen by weighted k-means in
  a perceptual colour space over the part of each picture the screen
  shows (`tools/aa_census.py`), so the green the DS fills the unseen
  rows with takes none of them. What you see: the same rooms, with
  some banding in gradients. The TV static shown for a place not yet
  visited is the DS's own three frames, unchanged. Nothing else in the
  game is re-quantised for size; the backgrounds' re-quantisation (under
  **Screen**, "Colour") is for the shared palette. (No switch: the 8-bit
  originals do not fit.)
- **The Game Boy Advance cartridge screens are not included.** The DS game
  looks for a *Gyakuten Saiban* Game Boy Advance cartridge in the console's
  second slot and, finding one, offers to unlock every episode from the
  start. The Loopy has no second cartridge slot, so neither screen can ever
  be reached; they are dropped, saving **55,040 bytes**. Nothing is lost
  by it: the port offers every case from the start anyway (**All four
  cases are offered from the start**, below).
- **Music is stored as notes, not as a reserve.** The original's sequence
  data for the four cases -- 28 tracks and 56 effects -- is re-baked for a
  synth that stores notes rather than samples, and measures **99,833
  bytes** against the 157,286 the port had set aside, freeing **57,453**.
  This is a change of storage, not of content: see **Sound** above for what
  the synth itself cannot reproduce.
- **Loading pauses.** Where unpacking a scene takes longer than the
  original's own transition, the extra pause is to be listed here with its
  length as measured on the console.

  **Not yet listed:** the lengths have still to be measured on a
  console. The emulator's timings cannot stand in for them
  ([docs/perf.md](docs/perf.md)).

  The shape of the pause is the original's: when the script asks for a
  picture, the DS's main loop runs neither the script nor the game state
  nor the objects until the picture's transfers are done (its loader
  `sub_0201EE94` spreads them over several frames; `0x02000EA8`-
  `0x02000F0C`), and the port's loop does the same around its own
  unpacking (`platform/lp_game.c`) -- one long frame instead of several
  short ones. That frame is not shown: the screen before the load stays
  up until the next frame has drawn the new picture's figures, which on
  the DS follow it a field later and here take several to draw, so the
  picture would otherwise stand empty for them. (No switch.)

## Saving

- **A save from Start is the port's own snapshot, not the DS's slot.**
  The DS's save is a snapshot of the whole running game, 21,896 bytes a
  slot, written after "Yes" to "Save game and suspend play?" from Start
  (or "Save cleared stage data up to this point?" at a section's end);
  Continue resumes a Start save at the very line and restarts a
  section-end save's part. The port does the same with its own records:
  the section-end save keeps the part, the progress
  byte that unlocks the episodes and the places in one record, checked
  as the DS checks its header; a save from Start writes, beside it,
  about 15 KB of the game as Start found it -- the globals, the script's
  context and where it stood, the display, the objects, the scene, the
  touch machine, the box's text, the sprites -- and Continue reads it
  back and goes on from the line, the screen rebuilt from it and the
  music restarted, as the DS's state 13 does; with a suspended game,
  Continue offers the DS's two rows, "From save point." and "From chapter
  start." (the part over from its start), as words on the strip. The
  difference: **a suspended game written by a
  build whose records had another shape is not read** -- Continue then
  starts its part over. A game saved under a choice's darkened scene comes
  back darkened, the character with it: the DS keeps that dim only in
  its palette memory, which its slot does not hold. (No switch.)
- **The questions are on their panel in the view.** The DS types them
  on its touch screen, on the red "SAVE" panel, with Yes and No as
  plates and "Press START at anytime during the game to save your
  data." along the bottom, while its top screen is blank -- or, when
  the part ends in a dialogue or after a case's reveal, keeps the scene
  or the title's logo with every sprite hidden. The port shows that top
  screen in the view (blank, or the picture with nothing over it), lays
  the panel over it where the touch screen has it, sliding in as the
  DS's does, types the line on it at the DS's place, and shows Yes, No
  and "Saving..." as the strip's words, the chosen one in the key's
  colour; the hint goes under the panel where the DS has it, sliding in
  with it, over the top screen the view shows. The DS fades its touch
  screen in and out around the question; the port runs those fades on
  its one screen. The erase prompt at power-on (B and R held) is shown
  the same way. (No switch.)
- **The save takes as long as "Saving..." takes to come up.** The
  DS's backup is written through a routine it polls until done, and the
  save screen counts on that write outlasting the "Saving..." plate's
  arrival (its answer would otherwise be lost). The cartridge's battery
  RAM is written at once, so the port reports the write as busy until
  "Saving..." is up, about a second after "Yes". (No switch.)

## The title

- **A Sticker Shock screen before the game.** The port's own: before the
  CAPCOM logo, the screen fades in to the Sticker Shock event's mark, its
  name and its address (loopystickershock.com), with the build's version
  at the lower right, holds two seconds and fades out. The version is the
  newest `vX.Y` tag in the repository's history (`tools/aa_version.py`;
  v0.0 before the first). (platform/lp_splash.c; `LP_SPLASH=0` in
  CFLAGS_EXTRA leaves it out.)
- **The title's plates are the strip's words.** New Game and Continue,
  the episode select's case plates and its arrows, and Continue's plate
  are drawn by the DS on its touch screen; the port shows the same
  choices as words on the status strip, with the same keys but on the
  title (Left and Right there, since the strip sets New Game, Continue
  and Settings side by side where the DS stacks its plates and takes Up
  and Down; Up and Down do nothing), Left and Right on the select, A and
  B, the same timings and the same sounds. The CAPCOM logo, the title's
  Ace Attorney logo and "Load failed." are the DS's own. (No switch.)
- **Settings on the title.** After New Game and Continue the title offers
  a third word, Settings, in the place the DS gives a third plate (its
  language switch, which the English cartridge never shows). Left and
  Right go round the three. Settings darkens the logo and lists the
  settings in the view, each with its value at the right (under its
  name when both do not fit on one line) and, after a blank line, its
  help where it has some; Up and Down choose one, A or Right step it to the
  next value and Left to the one before (a click on it chooses it and
  steps it), and B goes back to the title, keeping them in the
  cartridge's save memory apart from the saved game, so erasing the save
  leaves them. There is one, "Fast Forward Text": Read Only (as on a new
  cartridge: B fast-forwards only lines already read, as on the DS), All
  Text (every line), or Off (B fast-forwards nothing), with
  "If enabled, use B to quickly skip through text sequences" under it.
  (The capture builds that hold B through a case keep it at All Text:
  AA_SKIP_ALL.)
- **The episode select shows every case's art, whole, at 176
  colours.** The DS keeps a sepia courthouse for the case in play and
  reveals a case's 256 x 384 art once it is finished, sliding it down
  past the top screen as the cursor lands on it, so only half of it is
  ever seen at rest. The port shows each case's own art, finished or
  not, halved to 128 x 192 so the whole picture stands in the view at
  once, between black bands, at the 176 colours every background has
  (`tools/aa_pack_util.py`, FIT_HALF_PICTURES), with the DS's fade and
  no slide. (Switches: `AA_SELECT_ART_ALL` and `AA_SELECT_ART_FIT` in
  src/aa_title.c, both 1; `AA_SELECT_SCROLL_BY_HAND`, 0, is an earlier
  form that scrolled the full-width art with Up and Down and wants the
  art baked unhalved.) The sepia courthouse is carried for
  `AA_SELECT_ART_ALL` 0, at sixteen colours.
- **The case banner's two seconds run slower than the select's.** When
  an episode is picked, the DS raises a plate with the case's name in
  brown onto the top screen behind the "now" plate and blinks it for a
  second (sub_0204AA94: three 64 x 64 sprites, OAM 55-57), while the
  select's art fades out under it. The port draws the same plate where
  the DS has it, rising and blinking on the same frames, from the
  plate's box run-length coded in the cartridge (about 8 KB for the
  four). Its frames cost more than the select's do without it; the user
  tried it on the console and kept it. The fade is the select's art's
  alone, as the DS's BG3 fade is: the port's fade is its palette's, and
  a fade of BG3 alone takes only the picture's colours, so the strip
  stays lit. (Switch: `AA_CASE_BANNER` in src/aa_title.h, 1; 0 blinks
  the strip's plate in the banner's place, for the same 60 frames.)
- **All four cases are offered from the start.** The DS opens a case
  once the one before it is finished. Nobody meets this game for the
  first time on a Loopy, so the port's episode select offers all four
  from a fresh cartridge, and a case's end goes to the select, its
  cursor on the next case, with the logo held three seconds and no
  carousel walk or "A brand new Episode has been added." (there is
  nothing new to add). The save's progress is kept as the DS keeps it,
  so replaying an earlier case marks its text read, as on the DS.
  (Switch: `AA_ALL_EPISODES` in src/aa_title.c, 1; 0 gives the DS's
  unlocking and the walk below.)
- **After a case, the new episode's plate on the strip.** The DS walks
  its carousel of episode plates to the new case and turns its plate
  from "? ? ?" to the name, with "A brand new Episode has been added."
  typed on the touch screen, over the title's logo. The port keeps the
  walk's and the turn's timing and types the message in the box over
  the logo; the plate is the strip's words -- the episode's number, and
  "? ? ?" until the turn gives its name. (No switch.)
- **After case 4, no announcement.** The DS's last reveal walks its
  carousel to a fifth plate, turns it, plays a fanfare and types the same
  "A brand new Episode has been added." -- for "Rise from the Ashes",
  which the port does not carry, and which its episode select never
  offers. The port stops the music as that reveal does, holds the closing
  card's logo for three seconds, and goes on to the save question and the
  episode select with no walk, no turn and no message. (No switch.)

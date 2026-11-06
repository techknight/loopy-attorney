// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The script interpreter's state, shared by aa_vm.c (the opcodes) and
// aa_text.c (the glyph path). The fields are the ones the original keeps in
// its script context; each is commented with its offset there so a handler
// can be checked against the routine it was transcribed from. Addresses are
// in the USA ROM's ARM9.
//
// Nothing here touches hardware. What the interpreter asks of the outside
// (draw a glyph, play an effect) goes through the AaPort_ functions at the
// bottom, which the Loopy platform and the host harness each implement.

#ifndef __AA_VM_H__
#define __AA_VM_H__

#include <stdint.h>

// Context flags (the word at +0x00).
#define AA_CF_IN_WAIT      0x00000001u  // set while the wait-for-the-player opcode runs
#define AA_CF_ADVANCE      0x00000002u  // the wait advances without a key press
#define AA_CF_FIXED_SPEED  0x00000004u  // fast-forward has no effect on this text
#define AA_CF_HALTED       0x00000008u  // set by the halt opcodes on their first frame
#define AA_CF_CHOSEN       0x00000020u  // a choice has been resolved (the touch screen sets it)
#define AA_CF_BIT4         0x00000010u  // set by opcode 21; meaning not yet read
// Opcode 3E arms the pair 3E / 3F with both of these; 3F clears bit 9 once
// it has played its effect, and bit 8 when the key it waits for comes.
#define AA_CF_ARMED        0x00000080u  // opcode 3F has not started yet
#define AA_CF_WAIT_KEY     0x00000100u
#define AA_CF_EFFECT_DUE   0x00000200u
#define AA_CF_BITS79       0x00000280u  // opcode 3E sets both of the two above
#define AA_CF_BIT10        0x00000400u  // cleared by opcode 40; likewise
// The context's second word (+0x04): the slide strip's colours. Only the
// fifth case's sub-commands 0x35, 0x36 and 0x48 set them (0x0205BCA8,
// 0x0205BCC4, 0x0205C1F8), so in cases 1-4 the strip keeps its own; a
// slide's end clears all three (0x02017EC4-0x02017EE4).
#define AA_CF4_STRIP_FADED 0x00000200u  // each colour through sub_0201C088(c, 0x20, 0)
#define AA_CF4_STRIP_BLACK 0x00000400u
#define AA_CF4_STRIP_WHITE 0x00001000u
#define AA_CF_SKIP_OK      0x00000800u  // fast-forward allowed: the message was read before
#define AA_CF_SKIPPING     0x00002000u  // fast-forward is being held
#define AA_CF_ADVANCE_2    0x00004000u  // the same as AA_CF_ADVANCE, set elsewhere (not yet read)
#define AA_CF_GLYPH_SEEN   0x00008000u  // a glyph has been handled since the last opcode change
#define AA_CF_RUN_IN_FADE  0x00010000u  // the script runs on while a screen fade does
#define AA_CF_NO_MARK      0x00040000u  // do not mark the message being left as read

// The pad as the original keeps it at 0x020CDEDC: held, then newly pressed.
#define AA_KEY_A 0x0001u
#define AA_KEY_B 0x0002u
#define AA_KEY_UP   0x0040u
#define AA_KEY_DOWN 0x0080u
#define AA_KEY_X    0x0400u
#define AA_KEY_START 0x0008u
#define AA_KEY_R    0x0100u
// The cross-examination wants four more of the DS's bits, and the
// Loopy's pad has a button for every one of them (Start, L, R, A, B, C,
// D and a d-pad against the DS's A, B, Start, L, R and its own): next
// statement is **A or Right**, previous is **B or Left**, press is
// **L**, present is **R**.
#define AA_KEY_RIGHT 0x0010u
#define AA_KEY_LEFT  0x0020u
#define AA_KEY_L     0x0200u

typedef struct AaPad {
	uint16_t held;
	uint16_t pressed;
} AaPad;

#define AA_LINE_GLYPHS 32               // sub_020245B8 draws nothing past this column
#define AA_GLYPH_SPACE 0xFFu            // drawn, but never blips

typedef struct AaCtx {
	uint32_t flags;                 // +0x00
	uint32_t flags4;                // +0x04  AA_CF4_*
	const uint16_t *pc;             // +0x0C  the script pointer
	const uint16_t *msg;            // +0x10  start of the current message
	uint16_t token;                 // +0x14  current token; the glyph number once 0x80 is taken off
	uint16_t last_op;               // +0x16  the opcode sub_020249B0 last saw
	uint16_t prev_token;            // +0x18
	uint16_t scratch;               // +0x1C  per-opcode counter, zeroed when the opcode changes
	uint16_t scratch_saved;         // +0x1E
	uint16_t column;                // +0x20  glyphs on this line so far
	uint16_t pen_x;                 // +0x24
	uint16_t line;                  // +0x26
	uint8_t second_screen;          // +0x2C  non-zero in the touch screen's context (not ported)
	// +0x34..+0x42, the display offsets a shake keeps: AaGlobals'
	// layers_saved, as the port has one context.
	uint8_t window_shown;           // +0x2D
	uint8_t blip_hold;              // +0x32
	uint8_t voice;                  // +0x33  0, 1, 2
	int16_t margin;                 // +0x44  the text's x on screen; the centring look-ahead's margin
	uint16_t text_y;                // +0x46  the text's y on screen (sub_020244D0)
	uint16_t message;               // +0x4A
	uint16_t message_bank;          // +0x4E  0 or 0x100, added to the number when marking
	uint16_t message_count;         // +0x48  the section table's first word
	uint16_t next_message;          // +0x4C  where the go-to-next opcode goes
	uint8_t colour;                 // +0x50  0..3
	uint8_t speed;                  // +0x51  frames per glyph, before the English table
	uint8_t speed_saved;            // +0x52  restored when a choice is resolved
	uint8_t wait;                   // +0x53  frames waited for the current glyph
	uint8_t centre;                 // +0x5B  low nibble: 0 off, 1 each line, 2 one centred line
	uint8_t dirty_lines;            // +0x5D
	uint8_t chosen_wait;            // +0x5E  frames the choice opcode idles once resolved
	uint8_t speaker;                // +0x60
	uint8_t choice_hold;            // +0x61  frames the choice opcode ignores input
	uint8_t selection;              // +0x65  the choice's cursor
	// +0x58, +0x5A  **opcode 0F's two arguments, and their readers are
	// game state 6's.** `word58` is the message a press leads to --
	// `[1]` refuses to press a statement whose `word58` is 0, and `[4]`
	// hands it to the go-to -- and `byte5a` says whether the text
	// window stays up (set) or is put away through AaFrame_WindowStart
	// kind 3 (clear). See notes\docs\frame.md, game state 6.
	uint16_t word58;                // +0x58
	uint8_t byte5a;                 // +0x5A
	// +0x5F  **the same flag again, for the testimony's ending.** Game
	// state 6's `[5]` reads it exactly as `[4]` reads `byte5a`: set, the
	// window stays up (script on, window shown, the layer's scroll
	// zeroed, the halt cleared); clear, it is slid in through
	// AaFrame_WindowStart kind 3. Who writes it is not found yet.
	uint8_t byte5f;
	uint8_t halt;                   // +0x64  3: script_run returns before reading a token
	uint8_t mode_index;             // +0x70  which per-run state function (table 0x020B3C1C)
	uint8_t mode;                   // +0x71  the per-run state function's switch (0x63: idle)
	uint8_t mode_hi;                // +0x72  low nibble 1: no run; high nibble 1: no fast-forward input
	uint8_t mode_arg;               // +0x73  mode 0x62's sub-command (opcode 69)
	uint16_t mode_words[8];         // +0x74..+0x82, zeroed when mode 0 runs
	uint16_t word8a, word8c, word8e;// +0x8A..  opcode 6B's arguments: the sub-command's parameters
	uint32_t flags2;                // +0x390 bit 2: no blips
	uint8_t icon_item;              // +0x394 the court-record item the icon window shows
	uint32_t vram;                  // +0x68  where the next sprite's tiles go
	// +0x6C, +0x6E: an offset the sprites' frame (sub_02023E58) adds to
	// every script sprite not on the move, x then y. Nothing in cases
	// 1-4's paths has been seen writing them; they stay 0 until one is.
	int16_t sprite_dx, sprite_dy;
	uint8_t run_state;              // +0x395 the script runs only when this is 0 or 4
	uint8_t icon_style;             // +0x396 0: the window grows from the left; 1: the right
	uint8_t icon_direct;            // +0x398 opcode 76 names the icon itself; not ported
	uint8_t icon_level;             // +0x399 the box's size, 0..8
	uint8_t icon_tick;              // +0x39A
	uint8_t icon_phase;             // +0x39B 1 shown, 2 gone, 3/5 growing, 4/6 shrinking
	uint16_t word39c;               // +0x39C  set by opcode 44; not yet traced

	// The port's own, not the original's: set when a run meets something
	// that is not ported yet, so a walker can report it and stop.
	uint16_t trap_op;               // opcode + 1, or AA_TRAP_MODE
} AaCtx;

#define AA_TRAP_MODE 0x100u             // a state function, or a sub-command of mode 0x62's

#define AA_CF2_NO_BLIPS 0x00000004u

// The game's global state (0x020CEB08), as far as the interpreter uses it.
// Everything a script can change lives in this one block.
#define AA_FLAG_GROUPS 4
// The investigation's rooms at globals + 0x108, eight bytes each. Every
// investigation section copies its own table in (tools/aa_room_gen.py);
// the largest is 0xE0 bytes, so **28**, and a smaller guard would drop
// the writes opcodes 32 and 33 make to the last seven.
#define AA_ROOM_RECORDS 28

struct AaTouch;
struct AaSound;
struct AaObject;

// The display's shadow registers (0x020CE23C), as far as the fade uses them.
typedef struct AaDisplay {
	uint16_t blend_control;         // +0x48
	uint16_t blend_alpha;           // +0x4A
	uint16_t brightness;            // +0x4C  the hardware treats anything above 16 as 16
	uint16_t text_scroll_y;         // +0x0E  the text layer's: 0 in place, 0x1AF put away (81 lines down)
	uint16_t layer2_x, layer2_y;    // +0x10, +0x12  the layer the gavel and opcode 1F use
	uint16_t layer1_x, layer1_y;    // +0x14, +0x16
	uint32_t flags;                 // +0x50  bit 0x200: the text layer is shown
	// +0xA0: the second screen's brightness (its BLDY), which its fade
	// (AaFrame_Fade2) steps. Nothing shows it here; the waits on that
	// fade last as long as its steps from this level take.
	uint16_t brightness2;
} AaDisplay;

// The scene block (0x020CE060): what the script asks to be on screen. The
// scene code polls it, as in the original; no handler loads a picture.
// **The Talk screen's table** at scene + 0x5A8 = 0x020CE608, as many
// records as the largest section needs (section 11 copies 0x1E0 bytes in;
// section 1, 0x118). Each section's entry routine copies its own in, right
// after the room table (tools/aa_room_gen.py), and sub_0205548C -- the
// Talk screen, which loads it at 0x0205549C -- reads it: bytes 4-7 of a
// record are **four topic numbers**, the same shape as a room's four
// exits. The script only pokes byte 3, a flag, so it can enable a topic
// but never name a new one (tools/aa_census.py).
// The script's own sprites: eight records of 0x14 bytes at scene + 0x98,
// searched by ID (sub_0202899C). Opcode 39 puts one up, the rest move it.
#define AA_SCRIPT_SPRITES 8
// The far rests of a pan: a 512-wide picture shows x 0 or 0x100, a
// 256 x 384 one y 0 or 0xC0 (sub_0201F110's ends; the 384-wide kind,
// rest 0x80, has no picture in cases 1-4).
#define AA_SCROLL_REST_X 0x100
#define AA_SCROLL_REST_Y 0xC0
#define AA_SPRITE_FREE    0xFFu
#define AA_SPF_BUSY       0x02u         // opcode 3B sets it, 3D waits on it
#define AA_SPF_HIDDEN     0x04u

typedef struct AaSprite {
	uint8_t id;                     // +0x00
	uint8_t byte1;                  // +0x01  opcode 3C
	uint8_t byte2;                  // +0x02  zeroed by 3C and 4B
	uint8_t byte3, byte4;           // +0x03, +0x04  opcode 3B
	uint8_t flags;                  // +0x05
	uint8_t byte6, byte7;           // +0x06, +0x07  opcode 3B
	uint16_t attr0, attr1, attr2;   // +0x08, +0x0A, +0x0C  its OAM words, kept here
	uint16_t oam;                   // +0x0E  which OAM entry it uses
	uint32_t tiles;                 // +0x10  where its tiles were put
} AaSprite;

// 0x1E0 / 0x14 = 24, section 11's, the largest of cases 1-4. Case 5's
// sections copy 0x280, which is 32; they are out of scope.
#define AA_TALK_RECORDS 24
#define AA_TALK_SIZE    0x14

typedef struct AaScene {
	uint8_t flags;                  // +0x00
	uint16_t picture;               // +0x0C  the background's picture ID
	uint16_t picture_before;        // +0x10
	uint8_t picture_changed;        // +0x14  set by the script, cleared by the scene code
	uint8_t flags15;               // +0x15  bit 0, by opcode 4D's second argument
	uint8_t scrolling;              // +0x16  opcode 1D: the picture is a wide one
	// +0x1C the view's x across a wide picture. Game state 4's [1] starts
	// a pan only from 0, 0x80 or 0x100 and its [3] waits for one of them;
	// sub_0201F110, the scene's own frame, moves it by scroll_dx
	// (notes\docs\frame.md). That stepping is the renderer's and is
	// not in src/ yet.
	int16_t scroll_x;
	int16_t scroll_y;               // +0x1E  the same for a 256 x 384 picture
	int8_t scroll_dx, scroll_dy;    // +0x24, +0x25  its speed; the scene code scrolls
	uint16_t flags22;               // +0x22  bits 0x10, 0x20: the picture is wide to the left, to the right
	uint8_t talk[AA_TALK_RECORDS][AA_TALK_SIZE];    // +0x5A8 (opcode 37)
	AaSprite sprite[AA_SCRIPT_SPRITES];             // +0x98
} AaScene;

// The character's slide on or off (the block at 0x020CDECC), which opcode 1A
// starts: the counter runs 0 up to `limit` or `limit - 1` down to below zero,
// a frame at a time, and `kind` picks one of six ways to move (aa_anim.h).
typedef struct AaSlide {
	uint16_t running;               // +0x04  opcode 1A's second argument; 0: none
	uint8_t kind;                   // +0x06  arg1 << 1, plus bit 0 of arg2
	uint16_t character;             // +0x08  the character word to place mid-slide
	uint16_t slot;                  // +0x0A  and its animation
	int16_t counter;                // +0x0C
	int16_t limit;                  // +0x0E  always 0x1F
} AaSlide;

// The court record (the block at DAT_0203077C): two lists of item numbers,
// 0xFF marking an empty slot, kept without gaps.
// One byte a **place** at globals + 0x28C, 0x3C of them: 0 a place never
// offered, 2 one just chosen, 1 one seen. Every one of the eleven sites
// that touches the array indexes it by a folded place id -- the Move
// screen at 0x02056BC0, 0x02056CE8, 0x02056D28, 0x020579C0 and
// 0x0205811C, game state 4's [5] at 0x02035998 -- and sub_02025CE4's
// partial fill is 0x15, which is the place count of the 21-room
// sections. It is the unlock the Move screen and the cartridge's
// episode select share, not an episode list: the first 27 entries are
// the places (notes/docs/frame.md).
#define AA_PLACES 0x3C

// The most letters a verdict has: "NotGuilty".
#define AA_VERDICT_LETTERS 9
// The verdict's confetti: 31 pieces from OAM entry 57.
#define AA_CONFETTI_COUNT 31

// AaScreen.flags0c, from state7_sub3 and sub_02030C68.
#define AA_SCREEN_MARKS   0x04u         // draw the "!" and "?"
#define AA_SCREEN_SLIDING 0x02u

#define AA_RECORD_SLOTS 32
#define AA_RECORD_EMPTY 0xFFu
// **"Take That!"** -- the exclamation the game throws up when evidence
// is presented. Animation ID 4, slot 0x214, pair 164, twelve pieces over
// the whole 256 x 192. Game state 7's sub-state 7 creates it.
//
// **It was called the court record's panel here, and it is not.** The
// mistake is worth the line: sub-state 7 creates a full-screen object
// while the record is on screen, and "full screen, made by the record's
// state" read as a backdrop. Rendering it (`aa_anim.py --sheet 0x214`)
// shows red letters on a white star. What the state is really doing is
// **presenting** the selected item -- which is what B on the record's
// list screen asks for, and why the same case removes the answer banner
// and plays an effect.
#define AA_ANIM_TAKE_THAT 0x04u

// The lists and the screen that shows them are **one** block, not two
// that resemble each other. sub_02031AE8 seeds the lists at 0x020CDF88,
// and state7_sub6 reads them back out of the same block through the
// pointer at +0x14; game state 8's pop-up rides on the same bytes. The
// port declared the two halves as separate structs at first, so the
// seeding filled one object and the record screen read another, which is
// why it drew item 0 out of cleared memory (notes\docs\frame.md).
//
// Offsets are the original's throughout.
typedef struct AaScreen {
	int8_t pos;                     // +0x00 the slide's position, signed
	int8_t step;                    // +0x01 its velocity; also the phase a wait tests
	int8_t ring;                    // +0x02 the tilemap row index, 0 to 0x21
	uint8_t slide;                  // +0x03 which slide runs (table 0x020B3B8C)
	uint16_t x, x2;                 // +0x04, +0x06 the sprites' offsets
	uint8_t counter;                // +0x08 game state 6's entry steps it
	uint8_t byte9;                  // +0x09 and clears this
	uint8_t twin;                   // +0x0A the larger twin runs (sub_0201B378's kinds 5-8)
	uint8_t flag;                   // +0x0B
	// +0x0C is a flag byte of the record's own, not a page number:
	// state7_sub3 sets bit 2 and clears bit 1 when the slide stops, and
	// sub_02030C68 draws the "!" and "?" marks only while bit 2 is set.
	// state7_sub0 clears the whole byte.
	uint8_t flags0c;                // +0x0C cleared on entry
	// +0x0F is **the sub-state state7_sub3 goes to** once the slide has
	// stopped. The screens that own the list write it; nothing in game
	// state 7 does, which is the same division as the cursor at +0x0D.
	uint8_t next_state;             // +0x0F
	uint8_t selected;               // +0x0D the item the cursor is on
	uint8_t shown;                  // +0x0E a copy of the count taken on entry
	uint8_t evidence_count;         // +0x10 how many evidence items
	uint8_t profile_count;          // +0x11
	uint8_t flag12;                 // +0x12 cleared on entry
	// +0x14 is a pointer to whichever list is on show. Five sites write
	// it and every one stores rec + 0x18 or rec + 0x38 and nothing else
	// (state7_sub0 at 0x02031A48, and 0x0209235C / 0x02092378 /
	// 0x02095934 / 0x02095950), so the port keeps the choice rather than
	// the address.
	uint8_t profiles;               // +0x14 non-zero: the profiles list
	uint8_t evidence[AA_RECORD_SLOTS];      // +0x18
	uint8_t profile[AA_RECORD_SLOTS];       // +0x38
} AaScreen;

// The two names the original's code uses for the one block, kept because
// the routines that seed it and the routines that show it are different
// subsystems and read better apart.
typedef AaScreen AaRecord;

// An item as the script names it: bit 15 the profiles list, bit 14 "show
// it", the number below.
#define AA_ITEM_PROFILE 0x8000u
#define AA_ITEM_SHOW    0x4000u
#define AA_ITEM_NUMBER  0x3FFFu

void AaRecord_Clear(AaRecord *r);
// sub_02031AE8: cleared, then seeded with what part `part` begins with.
// 0 when the part is past cases 1-4, which leaves the record empty.
int AaRecord_Start(AaRecord *r, unsigned part);
// The script sprites marked free, as opcode 39 expects to find them
// (it allocates by asking sub_0202899C for ID 0xFF). Where the original
// does this is not traced yet, so the port does it where a scene starts.
void AaScene_Clear(AaScene *scene);
// The picture loaders' shared head (sub_0201C888 and its two siblings,
// through sub_0201EC30): the picture set, and for a wide or tall one the
// direction bits at +0x22 from the picture's own flags -- swapped end
// for end when the ID carries bit 15 -- and the view's start: the far
// rest when the next pan goes left or up, 0 otherwise -- measured on
// the DS in an emulator with a probe script.
void AaScene_SetPicture(AaScene *scene, unsigned picture);
// sub_0201E164: a picture's load on the main screen -- BG3's offsets put
// at 8, then AaPort_PictureShow. The core calls this, not the hook.
struct AaGlobals;
void AaScene_PictureShow(struct AaGlobals *g, unsigned word);
// sub_02030730: the item's index in its list, or -1.
int AaRecord_Find(const AaRecord *r, int profiles, unsigned item);
// sub_020306F4: the first empty slot of a list, or -1.
int AaRecord_FreeSlot(const AaRecord *r, int profiles);
// sub_0203060C: close the gaps in both lists and recount them.
void AaRecord_Compact(AaRecord *r);

typedef struct AaGlobals {
	uint32_t frames;                // +0x00  a frame counter (the advance arrow's bob reads it)
	uint8_t state;                  // +0x08  game state: the per-frame routine's index
	uint8_t sub_state;              // +0x09
	uint8_t state_b2, state_b3;     // +0x0A, +0x0B: with the two above, one 32-bit word to the original
	uint32_t return_state;          // +0x0C  the state word a handler saved before changing it
	uint8_t popup_step;             // +0x3E  the "added to the court record" pop-up (game state 8)
	uint8_t popup_item;             // +0x3F
	int8_t shake_dx, shake_dy;      // +0x12, +0x13  this frame's offsets
	uint16_t shake_frames;          // +0x20  opcode 27; counted down by the frame's update
	uint8_t shake_size;             // +0x22  0, 1, 2: offsets up to 1, 3, 7 pixels
	uint8_t card_option;            // +0x23  the shared cursor: the part card's choice
	                                //        (0 go on from the backup, 1 start the part),
	                                //        the title's, Yes 0 / No 1 in 0F and 1C
	uint8_t reveal;                 // +0x34  the case-end reveal: 1 after touch 01's
	                                //        mode 5 phase 0, 2 after phase 2 (case 4)
	uint32_t flags23c;              // +0x23C bit 0: the answer banner is up
	uint16_t word2e;                // +0x2E  set by opcode 6F; not yet traced
	uint8_t byte240;                // +0x240 opcode 65's two arguments, a nibble each
	uint8_t byte241;                // +0x241 the save prompt's own phase (sub_02028634)
	uint8_t byte23a;                // +0x23A read where a character is placed; set only by 69's sub-command 0x74 (0x0205D0CC)
	uint8_t script_on;              // +0x24  zero: sub_0202513C does not run the script
	uint8_t second_ctx;             // +0x25  which context go-to acts on; 1 also lets the wait take input
	// +0x2C  **the message a cross-examination began on.** Game state
	// 6's entry saves the context's +0x4A here, and its testimony state
	// refuses "previous statement" when the message before the current
	// one is this -- so it is what makes the first statement the first.
	uint16_t testimony_first;
	// **The verdict's word** (game state 9). `+0x0B` picks it: 0 is
	// "Guilty" and anything else "NotGuilty". The per-letter delay and
	// zoom step are the port's own -- the original keeps them in the
	// block at 0x020CED54, four bytes a letter, and the port needs only
	// these two of the four.
	uint8_t verdict_count;
	uint8_t verdict_delay[AA_VERDICT_LETTERS];
	uint8_t verdict_step[AA_VERDICT_LETTERS];
	// The confetti: the original keeps each piece only in its OAM entry
	// and reads it back out; the port composites, so it keeps them here
	// and writes the OAM from them. Same numbers either way.
	uint8_t confetti_x[AA_CONFETTI_COUNT];
	uint8_t confetti_y[AA_CONFETTI_COUNT];
	uint8_t confetti_pal[AA_CONFETTI_COUNT];
	// (+0x3A is AaSound.volume, sub_020259A0.)
	// **The display's offsets a shake keeps**: on the DS the context in
	// use's +0x34..+0x42, the port's one context's here (the cue that
	// shakes has no context to hand). Every shake that starts when none
	// runs copies them out of the display (AaFrame_ShakeBegin), each
	// frame of it writes them back with the jitter on, and its end puts
	// them back (AaFrame_Shake, AaFrame_ShakeStop): the layers stand still
	// through a shake. In the DS's order, display +0x14, +0x16, +0x10,
	// +0x12, +0x0C, +0x0E, +0x08, +0x0A; the port keeps no +0x0C, +0x08 or
	// +0x0A, so 4, 6 and 7 stay 0.
	uint16_t layers_saved[8];
	uint16_t rng;                   // +0x3C  sub_0201A1C0's state
	// The port's own: how many times the generator has been asked.
	// Matching the original is not about stepping it every frame, it is
	// about stepping it **in the same places** (docs\frame.md), and a
	// count is what makes that testable -- the verdict's confetti alone
	// is three draws for each of 31 pieces, every frame, for 240.
	uint32_t rng_draws;
	uint16_t fade_layers;           // +0x44  sub_02017E54's arguments, and its counter
	uint16_t fade_kind;             // +0x46  non-zero while a screen fade runs
	uint16_t fade_counter;          // +0x48
	uint8_t fade_period;            // +0x4A
	uint8_t fade_step;              // +0x4B
	uint16_t fade2_layers;          // +0x4C  the same five for the second screen (sub_02017AA8),
	uint16_t fade2_kind;            // +0x4E  stepped by AaFrame_Fade2 though nothing shows it
	uint16_t fade2_counter;         // +0x50
	uint8_t fade2_period;           // +0x52
	uint8_t fade2_step;             // +0x53
	uint16_t palfx_kind;            // +0x54  the palette effect: sub_02016E5C starts one and
	uint16_t palfx_mode;            // +0x56  AaFrame_PaletteFx is sub_02016F04's kinds 4 and 8,
	uint16_t palfx_counter;         // +0x58  the only ones anything starts (src/aa_frame.c)
	uint8_t palfx_period;           // +0x5A
	uint8_t palfx_level;            // +0x5B
	uint8_t palfx_trap;             // the port's: a palette-effect kind it has not got
	uint8_t byte37;                 // +0x37  bit 0 gates the object pass, bit 2 asks it to tidy
	// +0x68 **the room the player is in**, an index into `room` above.
	// Game state 4's [0] and [5] read it as `globals + 0x108 + room * 8`
	// to find the scene to load, and the Move screen writes it from one
	// of that record's four exits (notes\docs\frame.md). Objects are
	// made in it, which is what the first reading saw.
	uint8_t room_index;             // +0x68
	// The port's: the next object's place in the draw list. The DS's is
	// a linked list that needs no count; at 16 bits this wrapped after
	// 65,536 creations and drew a new object under older ones.
	uint32_t obj_order;
	uint8_t pass_trap;              // the port's: the pass met a branch that is not ported
	uint8_t state_trap;             // the port's: a game state it has not got
	// The port's: state 3 sub-state 0 ran without all of what the
	// original does. Nothing sets it now that every call there is
	// answered (src/aa_state.c); kept for the suspend record's shape.
	uint8_t scene_start_partial;
	uint8_t section;                // +0x69
	// +0x6A, the furthest the player has got, as case * 16 + the part's
	// index within it, and +0x28C, one byte a place. sub_02025CE4 moves
	// both forward and never back.
	// They are save state (M9); the scene's set-up is only where they are
	// written (src/aa_state.c, AaState_PartReached).
	uint8_t progress;               // +0x6A
	uint8_t place[AA_PLACES];       // +0x28C
	int8_t lives;                   // +0x6B  the penalty count left
	// The penalty's display (opcode 2B): what it counted down from, and two
	// bytes the drawing reads. Not yet traced.
	uint8_t penalty_frame;          // +0x64  which of the ten frames it is on
	uint8_t penalty_tick;           // +0x65  frames that one has been held
	uint8_t penalty_from;           // +0x66  the mark going, counted from the right; 0xFF none
	uint32_t flags0[8];             // +0x70  flag group 0: 256 bits
	uint32_t flags1;                // +0x90  flag group 1; handlers also set bits here directly
	uint32_t flags2[12];            // +0x94  flag group 2
	uint32_t flags3[5];             // +0xC4  flag group 3, up to the read-message bits
	uint32_t read_msgs[12];         // +0xD8  bit (message - 0x80): read before, so it may be skipped
	uint16_t anim_talk;             // +0x6C  the character's animations, set by opcode 1E
	uint16_t anim_idle;             // +0x6E
	uint8_t bank_flag;              // +0x2A  non-zero: message numbers are offset by 0x100 when marked
	// **The investigation's rooms**, the largest section's worth. A
	// record is the scene, three unused bytes and four exits, each a
	// room index with 0xFF for none; game state 4's [5] reads it as
	// `globals + 0x108 + globals[0x68] * 8` and the Move screen writes
	// globals[0x68] from bytes 4-7 of one. The section's table is
	// copied in on entry (tools/aa_room_gen.py) and opcodes 32 and 33
	// edit bytes 0 and 4-7 afterwards, which is how the script opens a
	// new place. The **talk** topics are a different table entirely
	// (0x14-byte records; tools/aa_census.py).
	uint8_t room[AA_ROOM_RECORDS][8];               // +0x108

	// **The two script sections are the host's now**, not two pointers
	// here. They are laid out as the game holds them -- a u32 count, u32
	// offsets from the section's start at +4 + 4n, then 16-bit tokens, in
	// the machine's byte order -- and messages below 0x80 are the
	// resident section's (0x020DAD80), the others the current one's
	// (0x0211E1C0), numbered from 0x80. What changed is only *where they
	// live*: the cartridge holds the table in ROM and two chunks of the
	// body in RAM, and the harness holds whole sections, and neither is
	// the VM's business. See AaPort_Script* below.
	// The port's own: the touch screen's machine, a block of its own in the
	// original (DAT_0203BE4C), reached from here so handlers need one pointer.
	struct AaTouch *touch;
	// Likewise the sound block (DAT_0202586C).
	struct AaSound *sound;
	// And the court record (DAT_0203077C).
	AaRecord *record;
	// The block at 0x020CDF88 that game states 7 and 8 share
	// (AaScreen, aa_state.h). state3_sub0 clears it at a scene's start,
	// along with the cross-examination's at 0x020CDEC4 and the
	// investigation's at 0x020CDF24.
	AaScreen *screen;
	AaScene *scene;
	AaSlide *slide;
	AaDisplay *display;
	// The pool of 32 objects (0x020D2C54; aa_anim.h).
	struct AaObject *objects;
	// The character's object (0x020D2CA8: the pool's second), and the byte at +5 of the block at
	// 0x020CDF24 that opcode 1E keeps: a character is on screen.
	struct AaObject *character;
	uint8_t character_shown;
	// +6, +0xA, +0xB, +0xC, +0xD, +0xE of the same block; not yet traced
	uint8_t ui_byte6, ui_byte8, ui_byte9, ui_bytea, ui_byteb;
	uint8_t ui_bytec, ui_byted, ui_bytee, ui_bytef;
	// +0 and +2 of the same block: Examine's eased cursor (touch state
	// 06, mode 2); +4 the cursor of Talk and of the command menu's
	// plates is `ui_bytea`... no: +4 is Talk's and Move's list cursor
	// (AaMove keeps Move's copy), +0xA the command menu's.
	int16_t ex_x, ex_y;
	uint8_t menu_cursor;            // +4
	// The port's: the interface element pool and the Move screen's
	// list, which the touch machine reads (src/aa_touch_inv.c).
	struct AaElements *elements;
	struct AaMove *move;
	// The port's: the main context's flags word, copied in by the touch
	// machine's frame for the pieces (sub_02038E88 reads 0x020CF4B4 + 0).
	uint32_t ctx_flags;
	// The port's: which baked hotspot table is installed in place of the
	// list at 0x020CE888, or AA_SPOT_NONE (src/aa_section.c, src/aa_spot.h).
	uint16_t spot_table;
	// The block at 0x020CDEC4. state3_sub0 clears it at a scene's start,
	// and it belongs to the **cross-examination**: game state 6's entry
	// writes +4 = 0x100, +2 = 0xE0, +0 = 0 and copies +2 into +3, and
	// game state 5 clears +1 (notes docs\frame.md). What the fields mean
	// individually is still open.
	uint8_t ui2_byte0, ui2_byte1, ui2_byte2, ui2_byte3;
	uint16_t ui2_word4;
	uint8_t ui2_byte6;              // +6: game state 5's parting speed
	// Byte 0 of the 0x14-byte block at 0x020CDF10 (the pop-up's, kept
	// with the backup): set to 1 by the cross-examination's title card
	// and the shout. Its reader is not yet found.
	uint8_t byte_df10;
	uint8_t tag_side;               // +0x239 the name tag's side, as the speaker opcode last drew it
	uint8_t byte244;                // +0x244 set by the window opcode's mode 3; not yet traced
	uint8_t byte245;                // +0x245 game state 7's sub-state 7 counts its frames here
} AaGlobals;

// The interface's 69 pieces, the wish list at touch block + 0xE38
// (src/aa_element.h has the routines).
#define AA_PIECES 69

// The four bits, and they are a pair of pairs: two for what is wanted
// and two for what has happened.
#define AA_PIECE_WANTED  0x01u          // bit 0: wanted now
#define AA_PIECE_BEFORE  0x02u          // bit 1: wanted last frame
#define AA_PIECE_GONE    0x04u          // bit 2: has finished leaving
#define AA_PIECE_ARRIVED 0x08u          // bit 3: has finished arriving

typedef struct AaPieces {
	uint8_t flags[AA_PIECES];
} AaPieces;

// One piece's own state, 16 bytes at touch block + 0x69C + n * 0x10
// (sub_02038E88).
typedef struct AaPieceState {
	uint8_t phase;                  // +0   0 waiting, 1 coming, 2 up, 3 going, 4 steady,
	                                //      5 timed, 6 going again, 7 suppressed
	uint8_t countdown;              // +1   frames left of the move, or of the press
	uint8_t pressed;                // +2   the press feedback is running
	int8_t element;                 // +3   the pool slot it took, -1 for none
	int16_t x, y;                   // +4, +6  where it is
	int16_t dx, dy;                 // +8, +0xA  its step
	uint8_t hold;                   // +0xC
} AaPieceState;

// The highlight rectangle's block at touch block + 0xE10 (sub_02037124,
// sub_02037054): the target, where it is now, and a quarter of the way.
typedef struct AaHighlight {
	int16_t target[4];              // +0    x, y, w, h
	int16_t now[4];                 // +8
	int16_t delta[4];               // +0x10
	uint8_t steps;                  // +0x1C
} AaHighlight;

// The touch screen's state machine (the block at DAT_0203BE4C), as far as
// the interpreter deals with it: requests go in, "busy" comes out. On the
// one-screen port it is what the status strip and the overlays stand in for.
#define AA_TOUCH_DEPTH 19               // 0xBC-byte records that fit below +0xE30

// A screen's four slots (0x1A bytes each at record + 0x1C): a plate, a
// label, a place. The fields the machine reads and writes; the rest is
// the DS's 3D quad, which the platform draws its own way.
// The court record's cursor block, sl + 0xDF0 = 0x020D44C4
// (src/aa_list.h has the arithmetic; src/aa_touch_record.c the screens).
// Two cursors and a tab, which is how the screen remembers where you
// were in each list.
typedef struct AaListCursor {
	uint8_t row, col;               // +0, +2 -- the evidence's
	uint8_t last_row;               // +1 -- its last page
	uint8_t profile_row, profile_col;       // +3, +5
	uint8_t profile_last_row;               // +4
	// +6: the tab's flip angle, 0..0xB4 in tens (the plate turns over),
	// and the entry's own count-in from 0x5A.
	uint16_t slide;
	uint8_t profiles;               // +8 -- the tab: 0 evidence, 1 profiles
	// +9, found 2026-09-22 with the decode in aa_list.c: **the row a
	// turn is heading to**, written while the page slides and read
	// when it lands.
	uint8_t target_row;
	// +0xD, +0xE: the evidence cursor saved when an item is presented,
	// put back by the list's mode 0 when +0xE9C (restore_cursor) says so.
	uint8_t saved_row, saved_col;
} AaListCursor;

#define AA_TOUCH_ELEMENTS 22

// One of a record's six 0x1A-byte slots (+0x1C, +0x36, +0x50, +0x6A,
// +0x84, +0x9E), laid out byte for byte as the DS has it: the screens'
// own names for the same bytes (AaTouchScreen) are the same storage.
typedef struct AaTouchSlot {
	uint8_t phase;                  // +0    the slot's own machine
	uint8_t sub;                    // +1
	uint8_t live;                   // +2    Move/Talk: a real entry (0 past the count)
	uint8_t delay;                  // +3    frames before it starts moving
	uint8_t pressed;                // +4    chosen: the label's second (gold) palette
	uint8_t hidden;                 // +5    the draw skips the plate (sub_0205548C, 0x02057F98)
	uint8_t bits;                   // +6    bit 1: this slot's animation is done
	uint8_t frame;                  // +7    the port's: where it is in a slide table
	int16_t x, y;                   // +8, +0xA
	uint8_t at0c[4];                // +0xC..+0xF
	uint16_t angle;                 // +0x10  0..0x8000, the flip or the rise
	uint8_t at12[4];                // +0x12..+0x15
	uint16_t size;                  // +0x16  percent
	uint8_t byte18;                 // +0x18  a speed or a count (the cross-examination's title)
	uint8_t at19;                   // +0x19
} AaTouchSlot;

#define AA_TOUCH_SLOTS 6

// One screen record's fields beyond kind/mode/phase/b3 (which stay in
// AaTouch's four arrays). From +0x1C to +0xB7 the record is its six
// slots, and every name below for a byte there is that byte: until
// 2026-10-26 they were separate fields, so a write under one name never
// reached a reader using another (notes: F72).
typedef struct AaTouchScreen {
	uint8_t count;                  // +3    entries (Move, Talk), or a countdown
	uint8_t taken;                  // +5    elements taken, and their slots
	// +6..+0x1B: twenty-two, up to where the slots begin -- the court
	// record's list takes eighteen (two a slot for eight, two arrows).
	uint8_t element[AA_TOUCH_ELEMENTS];
	union {
		AaTouchSlot slot[AA_TOUCH_SLOTS];
		struct {
			uint8_t at1c;
			uint8_t byte1d, byte1e, byte1f; // +0x1D..+0x1F  small counters
			uint8_t at20;
			uint8_t flag21;         // +0x21  Examine: the cursor is hidden
			uint8_t flags22;        // +0x22  slot 0's bits, as the menu reads them
			uint8_t at23;
			int16_t cursor_x, cursor_y;     // +0x24, +0x26  Examine's cursor
			// The court record's (src/aa_touch_record.c): positions the
			// DS's 3D engine drew, of which the port keeps the timing.
			// +0x24 and +0x26 slide its tab plates.
			int16_t word28, word2a; // +0x28, +0x2A  the name bar's x and the other tab's
			uint8_t at2c[3];
			uint8_t byte2f;         // +0x2F  the Check's page
			uint8_t at30[8];
			int8_t dir38;           // +0x38  the page turn's direction, 1 or -1
			uint8_t byte39;         // +0x39  the forced show's blink countdown
			uint8_t at3a;
			uint8_t byte3b;         // +0x3B  the cursor frame hidden (sub_020928E0 draws it at 0)
			uint8_t at3c[2];
			int16_t word3e, word40, word42; // +0x3E..  the cursor frame's x, y, and its label's rise
			uint8_t at44[0xE];
			uint8_t byte52;         // +0x52  dragging
			uint8_t at53[2];
			uint8_t byte55;         // +0x55
			uint8_t at56[2];
			int16_t word58;         // +0x58  the chosen icon's size, 0..0x100
			int16_t word5a, word5c, word5e, word60; // +0x5A..  the pen's drag, and a turn's angle
			uint8_t at62[0xD];
			uint8_t byte6f;         // +0x6F
			uint8_t at70[8];
			int16_t word78;         // +0x78  a countdown
			uint16_t word7a;        // +0x7A  the last slot's angle, as tested
			uint8_t at7c[8];
			// +0x84..: slot 4, the panel; its bits the machine reads as
			// +0x8A.
			uint8_t panel_phase;    // +0x84
			uint8_t panel_sub;      // +0x85
			uint8_t at86;
			uint8_t byte87;         // +0x87
			uint8_t at88;
			uint8_t byte89;         // +0x89
			uint8_t panel_bits;     // +0x8A  bit 0 arrived, bit 1 gone
			uint8_t at8b;
			uint16_t word8c, word8e;        // +0x8C, +0x8E  Move: the thumbnail's x, y; the record's panel and Back plate
			uint8_t at90[4];
			uint16_t panel_angle;   // +0x94  the panel's own angle (slot 4's +0x10)
			uint8_t at96[0xA];
			uint8_t bytea0;         // +0xA0  the guided record's step (fifth case)
			uint8_t ata1[5];
			int16_t worda6;         // +0xA6  the second bottom plate's y
			int16_t worda8;         // +0xA8  a page arrow's x
			uint8_t ataa[2];
			int16_t wordac;         // +0xAC  the other page arrow's x
		};
		struct {
			uint8_t at1c_plates[0x84 - 0x1C];
			// The cross-examination's two plates (src/aa_touch_xe.c):
			// slots 4 and 5, slot 4's phase, sub and bits being the
			// panel's bytes.
			AaTouchSlot plate[2];
		};
	};
	uint8_t byteb8;                 // +0xB8  which screen a request pushes
} AaTouchScreen;

// The examine block at +0xE00: the cursor's press timing.
typedef struct AaTouchExamine {
	uint8_t phase;                  // +0xE00  the leave's countdown, and a phase
	uint16_t x, y;                  // +0xE04, +0xE06
	int16_t dx, dy;                 // +0xE08, +0xE0A  accumulated movement
	uint8_t examinable;             // +0xE0C  something is under the cursor
	uint8_t held;                   // +0xE0D  frames the pen has been down
	uint8_t dragging;               // +0xE0E
} AaTouchExamine;


typedef struct AaTouch {
	uint8_t request;                // +0xE30 the pending request; 0: none
	uint8_t depth;                  // +0xE31 index of the current state record
	uint8_t busy_byte;              // +0xE32
	uint32_t busy_word;             // +0xE34
	// The first three bytes of each 0xBC-byte screen record, **and what
	// they are** (notes\docs\input.md): the touch screens are a stack
	// `depth` deep, and every one of the 29 state routines in the table
	// at 0x020B48E0 is the same four instructions --
	//
	//     p = sl + depth * 0xBC;
	//     its_own_mode_table[p[1]](sl);
	//
	// -- so `p[0]` is the screen's **kind**, `p[1]` the **mode** that
	// picks its routine, and `p[2]` the **phase** within that routine.
	// A screen is a three-level machine. The record's mode table is at
	// 0x020CA35C, 20 entries, and its mode 1 is the three phases that
	// move the cursor.
	//
	// Game state 8's sub-state 3 (0x02030E70) waits for all three at the
	// current depth to read 0x0B, 0 and 1 -- the court record's list, in
	// its own first phase -- which is why the port needs more than the
	// kind.
	uint8_t state[AA_TOUCH_DEPTH];  // +0 the kind
	uint8_t mode[AA_TOUCH_DEPTH];   // +1
	uint8_t phase[AA_TOUCH_DEPTH];  // +2
	// And byte 3: game state 6's title card waits for it to read 3
	// before the two halves come back to rise (0x0202EBDC).
	uint8_t state_b3[AA_TOUCH_DEPTH];
	uint8_t byteea0;                // +0xEA0 set by opcode 3F; not yet traced
	// +0xEA1, +0xEA2: the answer banner's entrance (sub_020373DC): a
	// phase and a count, the banner (object 0x44) and its arrows (0x46)
	// rising from y 0x78 by the count to 0x18; phase 10 takes them down.
	uint8_t banner_phase;
	int16_t banner_count;
	// +0xE98: the room's picture a screen keeps while it shows another --
	// written by the evidence examine (0x02050038), the Check
	// (0x02090764), Talk (0x02055744) and Examine (0x02058DEC), and by
	// the fifth case's touch states 11 and 1A (0x0208038C, 0x02076DCC);
	// read back by the examine and layout 0xE's pans (0x020383B4).
	uint32_t picture;
	uint8_t byteea4;                // +0xEA4 cleared when a section ends (opcode 16); not yet traced
	uint8_t skipped;                // +0xEA7 set by the wait opcode when it advances under fast-forward
	uint8_t byte6ec;                // +0x6EC cleared by sub-command 71; not yet traced
	// +0xE9C: the court record's mode 0 restores a saved row and column
	// when this is 1; game state 4's [0] clears it (notes\docs\frame.md).
	uint8_t restore_cursor;
	// The court record's (src/aa_touch_record.c):
	AaListCursor cursor;            // +0xDF0  the cursor block
	uint8_t tap_verdict;            // +0xE33  an item element's press: 1 moved the cursor, 2 a page back, 3 a page on
	// +0xE44 bit 0 lets the DS's pad A open an item's Check from the
	// detail. Nothing sets it: 0x0209BF54, once cited as its seeder,
	// writes +0x19E44 of its own block, and the detail's opening writes
	// it 0 (seen on the DS, 2026-10-26). The Loopy's A stands for the
	// Check *plate* instead (src/aa_touch_record.c); this stays 0.
	uint8_t a_opens_check;
	uint8_t byte_e4e, byte_e73;     // +0xE4E, +0xE73: no writer in the ARM9; read as 0
	uint8_t demo;                   // +0xE9D  the fifth case's guided record; 0 in cases 1-4
	uint8_t by_present;             // +0xE9E  the record was opened by the Present command
	// The screens' own fields, one set a record (src/aa_touch.h).
	AaTouchScreen scr[AA_TOUCH_DEPTH];
	AaTouchExamine ex;              // +0xE00
	AaPieces pieces;                // +0xE38: the 69-piece wish list
	AaPieceState piece[AA_PIECES];  // +0x69C: each one's own machine
	AaHighlight hl;                 // +0xE10
	uint8_t byte_698;               // +0x698
	uint8_t leaving;                // +0xE28  a screen is on its way out (the strip's cue)
	uint8_t highlight;              // +0xE29  0 placed, 2 following the cursor, 3 off
	uint8_t byte_e2a;               // +0xE2A  set once a screen's cursor is live
	uint8_t hold;                   // +0xE2C  the command menu's ten-frame hold
	uint8_t busy_echo;              // +0xEA5  sub_0203C214's one-frame echo of busy
	uint8_t art;                    // +0xEA6  the art set loaded (sub_020437CC)
	uint8_t byte_ea8;               // +0xEA8
} AaTouch;

// sub_0203BE18.
int AaTouch_Busy(const AaTouch *t);
// Request 0x42 held by state 1B, as the DS holds it: nothing answers or
// clears it until the script's next request replaces it (sub_0203BE50).
// The hosts' safety drop of a request no screen answers leaves it.
int AaTouch_RequestKept(const AaTouch *t);
// sub_0203BE50: ask for `request`; `lives` is the byte at globals + 0x6B.
// Returns the original's value: 1 when accepted.
int AaTouch_Request(AaTouch *t, unsigned request, int lives);

#define AA_DF_TEXT_LAYER 0x00000200u
#define AA_DF_WINDOW     0x00002000u    // the window; its four registers are not kept
#define AA_DF_LAYER_1    0x00000800u    // the layer below that one; opcode 1F turns it on
#define AA_DF_LAYER_2    0x00000400u    // the next layer up: the gavel's picture (sub_0205D5C0)

#define AA_SF_BIT2 0x04u                // scene +0x00 bit 2: set with the gavel's layer; not yet traced

// The halt byte (+0x64 of the context) while the text window slides.
#define AA_HALT_PUT_AWAY  1
#define AA_HALT_SLIDE_IN  3
#define AA_HALT_SLIDE_OUT 4
#define AA_WINDOW_AWAY    0x1AFu

#define AA_GF1_SHAKING   0x00000001u    // +0x90 bit 0 (opcode 27)
// +0x90 bit 4, set and cleared by opcode 26. **Still unnamed, and
// deliberately** (notes\docs\input.md): four readings agree that when
// it is set the interface does not appear, and they do not agree on
// how wide "the interface" is.
//
//   * game state 4's [1], [6] and [8] refuse **both** the menu and the
//     court record while it is set;
//   * the talk state refuses the **record** on it and the menu on bit
//     11 instead;
//   * a piece's phase 0 makes piece 5 skip its whole entrance, mark the
//     screen busy and land in its last phase.
//
// "The record is not offered" fits three of those and not the first;
// "the interface is suppressed" fits all four and is broader than
// anything proved. So it keeps the number until a fifth reading picks
// between them -- the day's lesson, applied to a name rather than to a
// field.
#define AA_GF1_BIT4      0x00000010u
#define AA_GF1_BIT10     0x00000400u    // +0x90 bit 10 (opcode 43); meaning not yet read
#define AA_GF1_BIT11     0x00000800u    // +0x90 bit 11 (sub-command 3A); meaning not yet read
#define AA_GF1_BITS89    0x00000300u    // +0x90 bits 8 and 9 (opcode 21); likewise
#define AA_GF1_BIT8      0x00000100u    // +0x90 bit 8 alone: the record's screens read it as "presenting"
#define AA_GF1_BIT9      0x00000200u    // +0x90 bit 9: the trial's present hands the item to the record's own state (7.7)

// sub_0201A170 / sub_0201A144: set or clear, and test, bit `bit` of a group.
void AaGlobals_FlagSet(AaGlobals *g, unsigned group, unsigned bit, int value);
int AaGlobals_Flag(const AaGlobals *g, unsigned group, unsigned bit);

// aa_frame.c ---------------------------------------------------------------

// The generator's state as the globals' initialiser (sub_02018A84) leaves it.
#define AA_RNG_SEED 0x0D37u

// sub_0201A1C0: the game's 16-bit random number generator; returns a byte.
unsigned AaFrame_Random(AaGlobals *g);
// The shake, from sub_02019490: call once a frame, before the game state.
void AaFrame_Shake(AaGlobals *g);
// sub_02017ADC's fade: call once a frame, after the script and game state.
void AaFrame_Fade(AaGlobals *g);
// The second screen's fade: sub_02017AA8 starts it, and sub_02017818
// steps it once every frame, at the very end of the frame and whether or
// not a picture is loading (0x02000F14).
void AaFrame_Fade2Start(AaGlobals *g, unsigned kind, unsigned period, unsigned step,
                        unsigned layers);
void AaFrame_Fade2(AaGlobals *g);
// sub_0201C288(c, level, 0): one colour toward sepia, rgb[] its red, green
// and blue in 0..31, in place. Level 0 is the colour (each channel times
// 31/32 in eight bits: 31 comes out 30), 0x1F and up is full sepia.
void AaFrame_Sepia(unsigned rgb[3], unsigned level);
// sub_02016F04's kinds 4 and 8: the banner's dim stepped back off, a level
// every `palfx_period` frames. In the frame beside the fade.
void AaFrame_PaletteFx(AaGlobals *g);
// sub_02017E88, at the end of the frame's update: step the slide's counter
// and end the slide when it runs out.
void AaFrame_SlideStep(AaCtx *ctx, AaGlobals *g);
// The tail of sub_0201F110, the scene's own frame: a wide or tall
// picture's pan, six pixels a frame between its rests, the objects
// carried with it. Call once a frame after the game state.
void AaFrame_Scroll(AaGlobals *g);
// sub_020193A8: end a shake now, the layers back in place.
void AaFrame_ShakeStop(AaGlobals *g);
// Before a shake is started: the display's offsets kept, if none runs
// (each starter's own copy, sub_02029C50 and the rest).
void AaFrame_ShakeBegin(AaGlobals *g);
// sub_02030290: a frame of the item icon window (opcodes 13 and 14). Call
// once a frame, after the text window's slide and before the game state.
void AaFrame_IconWindow(AaCtx *ctx, AaGlobals *g);
// sub_0201C4B0: start the text window's slide in (kinds 3, 5) or put it
// away (4, 6). The script is switched off until a slide in arrives.
void AaFrame_WindowStart(AaCtx *ctx, AaGlobals *g, unsigned kind);
// sub_0201C5EC: the slide's frame; call once a frame before the game state.
void AaFrame_Window(AaCtx *ctx, AaGlobals *g);

// aa_vm.c ------------------------------------------------------------------

// sub_02024FA4 (through sub_020250B4): leave the current message for
// another, marking the one left as read.
void AaVm_GoTo(AaCtx *ctx, AaGlobals *g, unsigned message);

// sub_0202376C / sub_02023720: the read-message bits.
void AaGlobals_MarkRead(AaGlobals *g, unsigned message);
int AaGlobals_WasRead(const AaGlobals *g, unsigned message);
// The title's "Fast Forward Text" (src/aa_vm.c): what B fast-forwards --
// only the messages read before (the DS's rule), every message, or none.
// A capture build's AA_SKIP_ALL keeps it at every message whatever is set.
#define AA_FF_READ  0u
#define AA_FF_ALL   1u
#define AA_FF_OFF   2u
#define AA_FF_MODES 3u
void AaVm_SetFastForward(unsigned mode);
unsigned AaVm_FastForward(void);
// The setting put on a context whose flags came from elsewhere -- a
// suspended game's, saved under another setting: All Text lets B take its
// message, Off does not, and Read Only leaves the flag the save carried
// (it was worked out from the read marks the save carries too).
void AaVm_FastForwardApply(AaCtx *ctx);

// The last step of the touch screen's choice state (sub_0203A070, step 3):
// take the outcome the selection names. Call when the confirmed choice's
// button has finished its blink and slide.
void AaVm_ChoiceResolve(AaCtx *ctx, AaGlobals *g);

// sub_020249E8: run the script for one frame.
void AaVm_Run(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// sub_0202513C: the script's frame -- the script run when it is on, then
// the script sprites stepped (src/aa_sprite.c). What the loop, and the
// testimony's keys, call once a frame.
void AaVm_Frame(AaCtx *ctx, AaGlobals *g, const AaPad *pad);
// sub_02023E58's first half: the eight script sprites' frame.
void AaSprite_Pass(AaCtx *ctx, AaGlobals *g);
// sub_02028F08: the script sprite with this ID, or 0.
AaSprite *AaSprite_Find(AaGlobals *g, unsigned id);
// sub_02028F38(id, 1, 0x800): the script sprite of this ID shown, made if
// it is not up (opcode 39's, and the evidence examine's mark); 0 when the
// eight records are full.
AaSprite *AaVm_SpriteShow(AaCtx *ctx, AaGlobals *g, unsigned id);

// aa_fx.c ------------------------------------------------------------------

// sub_0205AF68: a frame of the sub-command opcode 69 named (mode 0x62 of the
// per-run state function).
void AaFx_Run(AaCtx *ctx, AaGlobals *g);
// The go-to's tail (sub_02024FA4): with 0xFFFC in +0x82, the answer banner
// is taken down (sub-command 65 with 0xFF).
void AaFx_GoTo(AaCtx *ctx, AaGlobals *g);

// aa_text.c ----------------------------------------------------------------

// The glyph branch of sub_020249E8 for the token at ctx->pc (>= 0x80).
// Returns 1 when this frame's run is over (waiting, or a glyph was typed at a
// non-zero delay), 0 when the interpreter should go on to the next token.
int AaText_Glyph(AaCtx *ctx, const AaGlobals *g, const AaPad *pad);

// sub_02024874: set pen_x so the line starting at ctx->pc is centred.
void AaText_CentreLine(AaCtx *ctx);

// The delay in frames the glyph path would use now (after the English table
// and fast-forward), without changing anything. For tests and traces.
unsigned AaText_Delay(const AaCtx *ctx);

// What the core asks of its host -------------------------------------------

// **The script, which the host holds.** `current` picks the section: 0 is
// the resident one, whose messages are numbered below 0x80, and 1 the part
// being played, numbered from 0x80.
//
// The port used to carry both sections whole -- 272,462 bytes, 56% of its
// RAM. It cannot, and it does not have to: the VM only ever wants a word
// of the table and the bytes of one message, so those are the two calls,
// and where they come from is the host's.
//
// `AaPort_ScriptWord`'s `index` is an entry of the table at +4 + 4n, and
// the offsets in it are from the **section's own start**, table included,
// exactly as the original's `section + Word32(section, index)` is.
unsigned AaPort_ScriptCount(int current);
uint32_t AaPort_ScriptWord(int current, unsigned index);
// The section's bytes from `at`, contiguous for at least the longest
// message (18,176). Valid until the next call with the same `current`,
// which is enough: the VM asks once per message and then walks what it
// was given.
const uint8_t *AaPort_ScriptBody(int current, uint32_t at);

// sub_020245B8: draw glyph at (pen_x, line) in colour 0..3.
void AaPort_Glyph(unsigned glyph, unsigned pen_x, unsigned line, unsigned colour,
                  unsigned centre_mode);
// (Sound goes through aa_sound.h.)
// sub_0202424C: clear the text canvas.
void AaPort_TextClear(void);
// sub_020243F0: the text's 24 sprites (3 rows of 8, 32 px apart) placed at
// (margin, y), which is where the glyphs are drawn from.
void AaPort_TextPlace(unsigned margin, unsigned y);
// sub_0201ABB0: show speaker `speaker`'s name tag, on the right if `right`;
// speaker 0 removes it (sub_0201AB50).
void AaPort_NameTag(unsigned speaker, int right);
// An object's own sprites (the OAM entries it was given, its bytes +0x4E
// and +0x4F) disabled. Only hiding needs it: showing leaves them to the
// next draw.
struct AaObject;
void AaPort_ObjectShown(struct AaObject *obj, int shown);
// Opcode 46: one of two fixed overlays (by bit 0 of its argument) put into
// the background: a field of tile 0x42 with a 32 x 24 block of the overlay's
// own cells over it, and the overlay's palette.
void AaPort_Overlay(unsigned which);
// sub_0201E360's layer: case 3's opening grass on layer 2, drifting
// by the display's layer2_x (decision D31).
void AaPort_DriftLayer(void);
// Opcode 44: the testimony banner's graphics, the English pair or, in
// Japanese, the single block, and its palette.
void AaPort_BannerArt(int english);
// sub_0204EBC4(globals + 0xB, the touch state record's byte 4), which
// opcode 44 ends with. What it does is not traced.
void AaPort_BannerReady(unsigned a, unsigned b);
// Sub-command 66: a background loaded and put up at once, rather than asked
// for as opcodes 1B and 4D do (sub_0201EC30), and then shown (sub_0201E164,
// which passes the word on to the display routine).
void AaPort_PictureNow(unsigned picture);
void AaPort_PictureShow(unsigned word);
// sub_0201EC30 where the picture on the screen has to stay up until the
// show: the DS reads the new one into a buffer of its own (0x020EBDC0)
// and the old one fades out meanwhile (the episode select). A platform
// with one buffer, the one on the screen, unpacks it at the show.
void AaPort_PictureLater(unsigned picture);
// Its first form pastes a fixed block of 2 x 2 tiles at cell (5, 18)
// instead: /data.bin 0x01F49D80, 0xBF bytes packed (sub_0205D9BC).
void AaPort_PictureBlock(void);
// sub_0205D9BC(record, 1, mode) from the per-scene routines game state
// 4's [5] runs (sub_0205D77C): a packed block of tiles pasted into the
// room's picture at the place the record says -- a detail the story
// changes, such as a poster gone from a wall. `overlay` is which of the
// ten 16-byte records at 0x020C05B4 (0..9, in address order), `mode`
// the routine's third argument (bit 0: a 512-wide picture; bit 4: 4bpp).
// The records' art is not baked yet; the platform counts the call.
void AaPort_ScenePaste(unsigned overlay, unsigned mode);
// One of three groups of four sprites (sub_0202CD98, sub_0202CBDC,
// sub_0202CAA4) put at (x, y), or taken away. They are on the **main**
// screen, entries 30 to 33 of its OAM, at y 0x90, each with art of its own,
// and the character's slide moves them with it.
void AaPort_Control(unsigned which, int x, int y, int on);
// Its art loaded first (sub_0202CEE4 for control 0, sub_0202CD08 for 1).
void AaPort_ControlArt(unsigned which);
// Opcode 39: `size` bytes from /data.bin `offset` put at `dest` in sprite
// VRAM (slot 0x0F); the palette follows as a transfer of its own.
void AaPort_SpriteArt(uint32_t offset, unsigned size, uint32_t dest);
// The script's own sprites (opcodes 39-40 and the sprite pass,
// src/aa_sprite.c): entry `slot` (0x29 + the record's index) set, or
// hidden. On the DS they are the main screen's OAM, and the court
// record's entries 41 to 51 are the touch screen's -- two tables. The
// port has one, so the script's come through these and the record's
// through AaPort_SpriteOam / AaPort_HideSprite.
void AaPort_ScriptSprite(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2);
void AaPort_ScriptSpriteHide(unsigned slot);
// The three OAM words of entry `slot` set (opcode 39 and 3C).
void AaPort_SpriteOam(unsigned slot, unsigned attr0, unsigned attr1, unsigned attr2);
// The first two only, the third left as it is (game state 4's [5]: four
// 64 x 64 entries at y 0xE0 across the top of the room).
void AaPort_SpritePlace(unsigned slot, unsigned attr0, unsigned attr1);
// Entry `slot` of the main screen's OAM shadow disabled: its first attribute
// word set to 0x200. The main screen's shadow is 0x020D0054 and the touch
// screen's 0x020CFC54 -- sub_02021440, sub_020232C0 and sub_02022CF4 choose
// between them by an object's flag 0x8000, and index by entry from there.
void AaPort_HideSprite(unsigned slot);
// Opcode 1A: the 62 KB resource at /data.bin 0x021F2F00 unpacked and given
// to the slide (sub_02017F44), which is what it draws through.
void AaPort_SlideGraphics(void);
// Opcode 1F: the map of the layer the gavel also uses (0x020D5580) cleared,
// 21 rows of 0x80 bytes.
void AaPort_Layer2Clear(void);
// Opcode 27, first of overlapping shakes: remember the layers' positions.
void AaPort_ShakeBegin(void);
// The shake is over: put the layers back where they were.
void AaPort_ShakeEnd(void);
// The window's 0x140 map words cleared (opcode 1C, modes 1 and 4).
void AaPort_WindowClear(void);
// The window shown at once (mode 0): its palette loaded.
void AaPort_WindowShow(void);
// sub_02023A08(ctx, 0): show the advance arrow this frame; x includes the bob.
void AaPort_Arrow(unsigned x, unsigned y);
// sub_02018708(8) and sub_0205D5C0's loading: the gavel's full-screen picture
// (16 colours, 32 x 24 tiles) in the layer AA_DF_LAYER_2 shows, at scroll 8, 0.
void AaPort_GavelLoad(void);
// Sub-command 43: 0x140 words from +0x40 of the map the text window is in
// (0x020D1C54) cleared: rows 2 to 11.
void AaPort_BoxClear(void);
// Sub-command 65, each frame the banner rises: darken palettes to `level`
// (0..0x12; sub_0201C088 kind 3: each 5-bit channel c becomes
// c * (0x1F - level) >> 5, level 0 leaving it alone). `what`: the picture's
// (sub_0201BD98), the character's (sub_0201BCD0), the 16 colours at object
// palette 0x80 (sub_0201BC30 with pictures 3-5, sub_0201BB4C with none).
#define AA_DIM_PICTURE   1u
#define AA_DIM_CHARACTER 2u
#define AA_DIM_EXTRA     4u
void AaPort_Dim(unsigned level, unsigned what);
// sub_02030A3C(item): **an item's own art** -- its icon, its name and its
// detail panel, three blocks the record screen and the pop-up both put
// up. The name and the detail carry the item's text as art; the game has
// no text table for them.
void AaPort_ItemArt(unsigned item);

// sub_02030C68: the two marks at either end of the court record, 0 the
// left and 1 the right. The original writes OAM 34 and 35 with tiles
// 124 and 125 -- a blue "!" and a blue "?" -- at (0, 48) and (224, 48);
// the port draws them from the pack like the rest of this screen, so
// what crosses here is where they go and whether they are wanted.
void AaPort_ScreenMark(unsigned which, int shown, int x, int y);
// The item icon window (sub_02030290). `item` is a court-record item number:
// its 0x820-byte record (a 16-colour palette and a 64x64 icon) goes to a
// hidden 64x64 sprite at (16, 16) with style 0, (176, 16) with style 1
// (sub_020300F4; OAM 0xC010 / 0x1030 and 0xC0B0 / 0x10FC, palette 1).
void AaPort_IconLoad(unsigned item, unsigned style);
// The box in the map: (level + 1) squared cells of tile 0x38 inside a border
// (0x30-0x37), from cell 0x21 rightwards with style 0, from 0x3E leftwards
// with style 1 (sub_0202FF68, sub_0202FDDC).
void AaPort_IconBox(unsigned level, unsigned style);
// 0x140 map words from cell 0x20 cleared, as every growing frame does.
void AaPort_IconBoxClear(void);
// The icon's sprite shown (the box is full) or hidden.
void AaPort_IconShown(int shown);
// The eight corner cells the tear-down clears (0x21, 0x22, 0x41, 0x42 and
// 0x3D, 0x3E, 0x5D, 0x5E).
void AaPort_IconCorners(void);
// Sub-commands 0F and 12: the gavel's layer emptied (map zeroed, scroll 8, 0;
// display control 3).
void AaPort_GavelClear(void);
// Sub-command 71: the second screen's background becomes picture `picture`
// (sub_0201EC30 and sub_0201E164 on the block at 0x020CE0AC).
void AaPort_SecondPicture(unsigned picture);

#endif

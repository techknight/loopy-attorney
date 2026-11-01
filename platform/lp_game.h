// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The game loop on the Loopy (platform/lp_game.c): boot into the part's
// card and run the game's own frame from there.

#ifndef __LP_GAME_H__
#define __LP_GAME_H__

void LP_GameInit(void);
void LP_GameStep(unsigned held, unsigned pressed);
// The next LP_GameStep runs this many of the game's frames before it draws
// (at least one): the fields that have passed since the last step began.
void LP_GameCatchUp(unsigned frames);
// 1 when the step just run should not be presented: its last frame
// loaded a picture whose figures the next frame draws. Once at a time.
int LP_GameHoldPresent(void);
// A sticker's frame has just been presented: print it now (the main
// loop, after the present). The strip's word meanwhile and after a print
// that failed, or 0.
int LP_GamePrintDue(void);
void LP_GamePrint(void);
const char *LP_GamePrintWord(void);

unsigned LP_GameFrames(void);
unsigned LP_GameStepMS(void);
unsigned LP_GameStepPeak(void);
unsigned LP_GameTrapsStepped(void);
unsigned LP_GameStatesWanted(void);
unsigned LP_GameRequestsDropped(void);
unsigned LP_GameChoices(void);

struct AaCtx;
struct AaGlobals;
const struct AaCtx *LP_GameCtx(void);
const struct AaGlobals *LP_GameGlobals(void);

int LP_GameUnpackError(void);

// **The suspended game** (decision D24 B), the records' side. At Start
// (AaPort_SaveState) where the script stands is taken; the write, from
// the save question's Yes, puts the records beside the slot (1 whole, 0
// not); Valid says the image is there and has this build's shape; Read
// puts every record back and re-points it (1 done).
void LP_GameSuspendMark(void);
int LP_GameSuspendWrite(void);
int LP_GameSuspendValid(void);
int LP_GameSuspendRead(void);

#endif

// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The layer-2 picture (platform/lp_layer2.c): the gavel's burst, or one
// of opcode 46's two overlays. AaPort_GavelLoad, AaPort_GavelClear and
// AaPort_Overlay are declared with the rest of the port interface in
// src/aa_vm.h; what is here is the Loopy's own half.

#ifndef __LP_LAYER2_H__
#define __LP_LAYER2_H__

struct AaDisplay;

// Composite it into the frame while the core has AA_DF_LAYER_2 on.
// Between LP_FbClear() and the dialogue box, like any other writer: the
// DS puts this layer under the text window too.
void LP_Layer2Draw(const struct AaDisplay *d);
// A picture has arrived on the layer BG2 shares with the burst.
void LP_Layer2Drop(void);
void LP_Layer2Repalette(void);          // after the court record had the banks

// For a bring-up ROM's readout.
unsigned LP_Layer2Loads(void);
int LP_Layer2LastResult(void);
int LP_Layer2Loaded(void);

#endif

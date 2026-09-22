// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The gavel's burst (platform/lp_gavel.c). AaPort_GavelLoad and
// AaPort_GavelClear are declared with the rest of the port interface in
// src/aa_vm.h; what is here is the Loopy's own half.

#ifndef __LP_GAVEL_H__
#define __LP_GAVEL_H__

struct AaDisplay;

// Composite the burst into the frame while the core has AA_DF_LAYER_2 on.
// Between LP_FbClear() and the dialogue box, like any other writer: the
// DS puts it under the text window too.
void LP_GavelDraw(const struct AaDisplay *d);

// For a bring-up ROM's readout.
unsigned LP_GavelLoads(void);
int LP_GavelLastResult(void);
int LP_GavelLoaded(void);

#endif

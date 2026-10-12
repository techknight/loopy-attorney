#include "serial.h"
#include "loopy/bios.h"
#include "lp_clock.h"

void LP_SeeISR(void);          // platform/lp_video.c

/*
All vector functions MUST be declared with __attribute__((interrupt_handler)) to
return properly. Not strictly necessary for halting functions but done for best
practice. Small functions may also have __attribute__((section(".smallfunc")))
to place them in the small space between vector table and the main entry point.
*/

__attribute__((interrupt_handler))
__attribute__((section(".smallfunc")))
void doNothing(void) { /*asm volatile ("nop");*/ }

__attribute__((noreturn))
__attribute__((interrupt_handler))
__attribute__((section(".smallfunc")))
void halt(void) { while(1); }
#define RESERVED halt

// A CPU exception -- an illegal instruction, an illegal slot, a CPU or
// DMA address error -- halted in silence, which on the screen is a
// frozen frame with the emulator alive and nothing on the serial port
// (case 3's route run, 2026-09-28: ten minutes on one line of text).
// Each stub hands the reporter the vector and the frame the CPU
// pushed, PC then SR (the SH-1 saves SR first, so at entry [r15] is
// the PC and [r15 + 4] the SR), and the reporter (platform/lp_sys.c)
// prints them and the main line's last breadcrumb before halting.
void LP_ExceptionReport(unsigned kind, const unsigned long *frame)
	__attribute__((noreturn));
void exc_illegal(void);
void exc_slot(void);
void exc_cpu_address(void);
void exc_dma_address(void);
__asm__(
"	.text\n"
"	.align 2\n"
"	.global _exc_illegal\n"
"_exc_illegal:\n"
"	bra 1f\n"
"	mov #4, r4\n"
"	.global _exc_slot\n"
"_exc_slot:\n"
"	bra 1f\n"
"	mov #6, r4\n"
"	.global _exc_cpu_address\n"
"_exc_cpu_address:\n"
"	bra 1f\n"
"	mov #9, r4\n"
"	.global _exc_dma_address\n"
"_exc_dma_address:\n"
"	mov #10, r4\n"
"1:	mov r15, r5\n"
"	mov.l 2f, r0\n"
"	jmp @r0\n"
"	nop\n"
"	.align 2\n"
"2:	.long _LP_ExceptionReport\n"
);

// Vector table laid out according to SH7021 datasheet tables 4.2, 5.3.
__attribute__((section (".vectors"), used))
void (* const vector_table[])(void) = {
/* Reset vectors */
/* Never used, BIOS has its own at address 0 */
	// Power-on reset
	RESERVED, RESERVED,
	// Manual reset
	RESERVED, RESERVED,
/* CPU interrupts */
/* Always active, except User Break masked at level 15 */
	// General illegal instruction
	exc_illegal,
	// (Reserved for system use)
	RESERVED,
	// Illegal slot instruction
	exc_slot,
	// (Reserved for system use)
	RESERVED, RESERVED,
	// CPU address error
	exc_cpu_address,
	// DMA address error
	exc_dma_address,
	// NMI
	doNothing,
	// User Break
	doNothing,
	// (Reserved for system use)
	RESERVED, RESERVED, RESERVED, RESERVED,
	RESERVED, RESERVED, RESERVED, RESERVED,
	RESERVED, RESERVED, RESERVED, RESERVED,
	RESERVED, RESERVED, RESERVED, RESERVED,
	RESERVED, RESERVED, RESERVED,
	// Trap instruction (user vectors)
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
/* IRQ and on-chip module interrupts */
/* Set nonzero, nonmasked priority in IPRA-IPRB to enable */
	// IRQ0..IRQ7. IRQ0 is the VDP's raster compare: the see-through
	// box's palette swap (platform/lp_video.c).
	LP_SeeISR, doNothing, doNothing, doNothing,
	doNothing, doNothing, doNothing, doNothing,
	// DMAC0..DMAC3 (DEI, Reserved)
	doNothing, RESERVED,
	doNothing, RESERVED,
	doNothing, RESERVED,
	doNothing, RESERVED,
	// ITU0..ITU4 (IMIA, IMIB, OVI, Reserved)
	bios_isrAutoUpdateBgm, doNothing, doNothing, RESERVED,
	// ITU1: compare match A drives the millisecond clock in
	// platform/lp_clock.c, and with it the MIDI transmitter in
	// platform/lp_sound.c. ITU0 above belongs to the BIOS, for BGM.
	LP_ClockISR, doNothing, doNothing, RESERVED,
	doNothing, doNothing, doNothing, RESERVED,
	doNothing, doNothing, doNothing, RESERVED,
	doNothing, doNothing, doNothing, RESERVED,
	// SCI0..SCI1 (ERI, RxI, TxI, TEI)
	serial_isrERI0, serial_isrRxI0, doNothing, doNothing,
	// SCI1 is the synth's MIDI input (platform/lp_sound.c). It is
	// transmit-only and paced off the ITU1 tick rather than off TxI, so
	// its vectors stay unused and its interrupt priority stays zero.
	doNothing, doNothing, doNothing, doNothing,
	// PRT PEI
	doNothing,
	// Reserved
	RESERVED, RESERVED, RESERVED,
	// WDT
	halt,
	// REF CMI
	halt,
	// Reserved
	RESERVED, RESERVED
};

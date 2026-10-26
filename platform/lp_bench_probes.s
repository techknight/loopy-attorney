! Loopy Attorney
! Copyright (C) 2026 Derek Quenneville
! SPDX-License-Identifier: GPL-2.0-or-later
!
! BENCH=mem: the probes platform/lp_bench_mem.c times. Each is one kind of
! instruction sixteen times over, in a loop of `iterations` (r5), with the
! addresses in r4 and r6 and a value to store in r7:
!
!     void probe(volatile void *a, uint32_t iterations, volatile void *b,
!                uint32_t value);
!
! The loop's own cost is three instructions (add, tst, bf taken), the same
! in every probe, so two probes subtract. No literal pool and only relative
! branches: each probe can be copied anywhere and called there, which is
! how the bench measures where code runs from (cartridge ROM, work RAM,
! the CPU's 1 KB on-chip RAM). `_end` marks each probe's last byte + 1.
! Kept out of every other build by --gc-sections (nothing else refers to
! the section).

	.section .text.lp_bench_mem,"ax"

	.macro PROBE name, body:vararg
	.align 2
	.globl _lp_bm_\name
_lp_bm_\name:
1:
	.rept 16
	\body
	.endr
	add	#-1, r5
	tst	r5, r5
	bf	1b
	rts
	nop
	.globl _lp_bm_\name\()_end
_lp_bm_\name\()_end:
	.endm

	! Two addresses, one after the other: the reads and writes that cross
	! a DRAM row each time (a and b a row apart). Eight pairs, sixteen
	! accesses, as the others.
	.macro PROBE2 name, first, second
	.align 2
	.globl _lp_bm_\name
_lp_bm_\name:
1:
	.rept 8
	\first
	\second
	.endr
	add	#-1, r5
	tst	r5, r5
	bf	1b
	rts
	nop
	.globl _lp_bm_\name\()_end
_lp_bm_\name\()_end:
	.endm

	PROBE	nop, nop
	PROBE	rd16, mov.w @r4, r1
	PROBE	rd32, mov.l @r4, r1
	PROBE	rd8, mov.b @r4, r1
	PROBE	wr16, mov.w r7, @r4
	PROBE2	rd16x2, "mov.w @r4, r1", "mov.w @r6, r1"
	PROBE2	wr16x2, "mov.w r7, @r4", "mov.w r7, @r6"

	.end

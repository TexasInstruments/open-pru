;  SPDX-License-Identifier: BSD-3-Clause
;  Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

;***************************************************************************************
;   File:     gen.asm
;
;   Brief:    Pulse generator for the PRU edge-capture example. PRU0 of ICSSG0 drives
;             R30 bit 16 (pad PRG0_PRU0_GPO16) with pulses of known width, so that
;             RTU_PRU0 (cap.asm) has edges whose timing is known to the cycle.
;
;   Hardware: LP-AM243 (AM2434). Nothing is wired to the pad.
;
;   Shared RAM table, local address 0x10000 (host global 0x30010000):
;             [0] go flag, written 1 by the host (the host clears it to 0 before each run)
;             [1] number of rows
;             [2] done magic 0x600D600D, written here when finished
;             [3] gap loops g
;             rows from 0x10010, 8 bytes each: (n, repetitions)
;             Rows, n, g and the repetitions must each be at least 1: their loops
;             are sub then qbne, so a 0 wraps to 2^32 passes. The host writes no 0.
;
;   Pulse model (PEAK cycles, every PRU instruction below is 1 cycle):
;             high  = 2n + 2   (set, mov, n x (sub + qbne), then clr takes effect)
;             low   = 2g + 4   (clr, mov, g x (sub + qbne), sub, qbne)
;             period = 2n + 2g + 6
;
;   Loops: GEN_WAIT waits for the host's go flag and is unbounded on purpose (the host
;   starts the core and then sets the flag). All other loops are bounded by n, g and
;   the row repetitions read from the table. After the last row the core halts.
;***************************************************************************************

; CCS/makefile specific settings
    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main            ; the linker's --entry_point is main, as in examples/empty
    .sect       ".text"

    .asg    R30,  GPO_REG
    .asg    16,   PULSE_BIT
    .asg    0x10000,  TABLE_ADDR
    .asg    0x10010,  ROWS_ADDR
    .asg    0x600D600D, DONE_MAGIC

main:
    zero    &r0, 120
    clr     GPO_REG, GPO_REG, PULSE_BIT
    ldi32   r1, TABLE_ADDR
GEN_WAIT:                          ; intentionally unbounded: the host sets the go flag
    lbbo    &r2, r1, 0, 4
    qbeq    GEN_WAIT, r2, 0
    lbbo    &r3, r1, 4, 4          ; rows
    lbbo    &r9, r1, 12, 4         ; gap loops
    ldi32   r4, ROWS_ADDR
GEN_NEXT_ROW:
    lbbo    &r5, r4, 0, 8          ; r5 = n, r6 = reps
GEN_REP:
    set     GPO_REG, GPO_REG, PULSE_BIT
    mov     r7, r5
GEN_HIGH_LOOP:
    sub     r7, r7, 1
    qbne    GEN_HIGH_LOOP, r7, 0
    clr     GPO_REG, GPO_REG, PULSE_BIT
    mov     r8, r9
GEN_GAP_LOOP:
    sub     r8, r8, 1
    qbne    GEN_GAP_LOOP, r8, 0
    sub     r6, r6, 1
    qbne    GEN_REP, r6, 0
    add     r4, r4, 8
    sub     r3, r3, 1
    qbne    GEN_NEXT_ROW, r3, 0
    ldi32   r2, DONE_MAGIC
    sbbo    &r2, r1, 8, 4
    halt

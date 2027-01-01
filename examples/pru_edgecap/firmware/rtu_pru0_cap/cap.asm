;  SPDX-License-Identifier: BSD-3-Clause
;  Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

;***************************************************************************************
;   File:     cap.asm
;
;   Brief:    Edge capture for the PRU edge-capture example. RTU_PRU0 of ICSSG0 polls R31
;             bit 16 (the pad PRU0 drives, read back through the ICSSG GPI path) every
;             2 cycles and stores one event, (cycle stamp, new level), per edge into
;             shared RAM at 0x18000, 8 bytes each, up to 4096 events.
;
;   Running time r5 is in PRU cycles: +2 per poll, +K (rising) or +K+1 (falling) for
;   the cycles the edge handler used. r5 is a software count, not a timer: when the
;   sbbo of an event waits because another master (the R5F) is accessing shared RAM,
;   those cycles are not counted and the next stamp reads early. The host therefore
;   stays off shared RAM while a capture runs (README.md, Timing notes).
;
;   Status words at 0x10100: [0] 'RUN!' once the core polls. [1] events written,
;   [2] final r5 and [3] 0xCAFE0001 are written only when the buffer fills (CAP_FULL);
;   in a normal run they stay at the 0 the host cleared them to, and the host counts
;   events from the log.
;
;   Timing (PEAK cycles):
;     poll loop        2 cycles per pass (add, qbbc/qbbs)
;     rising handler   mov, ldi, sbbo (8 bytes), add, qbeq, add        K = 8, set by measurement
;     falling handler  the same six instructions plus qba CAP_LOW_POLL           K+1 = 9, set by measurement
;     Counting cycles gives the same 8 and 9: one per instruction, plus 2 more for the
;     8-byte sbbo.
;     smallest pulse logged: 10 cycles (handler 8 plus one poll); shorter pulses
;     are caught but log as 10 cycles.
;
;   Loops: CAP_LOW_POLL and CAP_HIGH_POLL poll until the pin changes and are unbounded on purpose; the
;   core runs until the host disables it. The event buffer is bounded: the core stops
;   with the full flag when 4096 events are stored.
;***************************************************************************************

; CCS/makefile specific settings
    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main            ; the linker's --entry_point is main, as in examples/empty
    .sect       ".text"

    .asg    R31,        GPI_REG
    .asg    16,         PULSE_BIT
    .asg    0x10100,    STATUS_ADDR
    .asg    0x18000,    EVENT_BASE
    .asg    0x20000,    EVENT_END       ; 4096 events x 8 bytes
    .asg    0x52554E21, RUN_MAGIC       ; 'RUN!'
    .asg    0xCAFE0001, FULL_MAGIC
    .asg    8,          K               ; edge handler cycles added to r5

main:
    zero    &r0, 120
    ldi32   r1, STATUS_ADDR
    ldi32   r6, EVENT_BASE
    ldi32   r7, EVENT_END
    ldi32   r2, RUN_MAGIC
    sbbo    &r2, r1, 0, 4
CAP_LOW_POLL:                       ; intentionally unbounded poll
    add     r5, r5, 2
    qbbc    CAP_LOW_POLL, GPI_REG, PULSE_BIT
    mov     r8, r5
    ldi     r9, 1
    sbbo    &r8, r6, 0, 8
    add     r6, r6, 8
    qbeq    CAP_FULL, r6, r7
    add     r5, r5, K
CAP_HIGH_POLL:                      ; intentionally unbounded poll
    add     r5, r5, 2
    qbbs    CAP_HIGH_POLL, GPI_REG, PULSE_BIT
    mov     r8, r5
    ldi     r9, 0
    sbbo    &r8, r6, 0, 8
    add     r6, r6, 8
    qbeq    CAP_FULL, r6, r7
    add     r5, r5, K+1             ; falling handler has one more instruction (qba CAP_LOW_POLL)
    qba     CAP_LOW_POLL
CAP_FULL:
    ldi32   r2, EVENT_BASE
    sub     r3, r6, r2
    lsr     r3, r3, 3
    sbbo    &r3, r1, 4, 4
    sbbo    &r5, r1, 8, 4
    ldi32   r2, FULL_MAGIC
    sbbo    &r2, r1, 12, 4
    halt

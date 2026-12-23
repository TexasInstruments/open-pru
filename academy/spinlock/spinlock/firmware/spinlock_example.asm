; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

;******************************************************************************
;   File:   spinlock_example.asm
;
;   Brief:  Pure-assembly example of acquiring and releasing the PRU-local
;           hardware spinlock over the broadside interface (XIN/XOUT).
;
;   Hardware semantics (PRU_ICSSG local spinlock accelerator):
;       - Reached over the broadside interface with XIN/XOUT using broadside
;         device id (XID) 0x90 (= 144), which selects the *local* spinlock.
;       - The lock id (0..63) is presented in R1.b0.
;       - ACQUIRE: XIN returns acquisition status in R1.b3; bit 0 set means the
;         lock is now owned by this core. Busy-wait until bit 0 is set.
;       - RELEASE: XOUT with the same lock id in R1.b0 frees the lock. The
;         XOUT operand is R1.b3, as for the acquire; the lock id is still
;         taken from R1.b0, so R1.b0 must hold the id when the XOUT runs.
;
;   Steps to build:
;       Run make in academy/spinlock/spinlock (see readme.md). It assembles and
;       links this file into one firmware image per PRU core.
;******************************************************************************

; Required for building .out with an assembly file
    .retain
    .retainrefs

INT_SPIN_XID    .set    144     ; XID 0x90 - local PRU spinlock accelerator
SPINLOCK_ID     .set    0       ; lock id 0-63, fixed in PRU firmware

;******************************************************************************
;   Macro: m_spinlock_acquire
;       Acquire the spinlock and busy-wait until successful.
;
;   Pseudocode:
;       R1.b0 = SPINLOCK_ID
;       do { XIN(XID 0x90) -> R1.b3 } while (R1.b3 bit 0 == 0)
;
;   Registers modified : R1.b0 (lock id), R1.b3 (status, bit 0 = 1 on exit)
;   Registers preserved: all others
;   Peak Cycles : 3 if the lock is free; unbounded while another core holds it
;                 (2 cycles per retry). Hand-counted at one cycle per
;                 instruction, assuming the broadside xin completes in one
;                 cycle; not measured separately on hardware.
;******************************************************************************
m_spinlock_acquire  .macro
    ldi     r1.b0, SPINLOCK_ID          ; lock id (0-63)
    ; INTENTIONALLY_UNBOUNDED_LOOP: waits as long as another core holds the
    ; lock. A holder that never releases stalls this core here.
ACQUIRE_RETRY?:
    xin     INT_SPIN_XID, &r1.b3, 1     ; attempt acquire; status in R1.b3
    qbbc    ACQUIRE_RETRY?, r1.b3, 0    ; bit 0 clear -> not acquired, retry
    .endm

;******************************************************************************
;   Macro: m_spinlock_release
;       Release the spinlock. Must follow m_spinlock_acquire (lock id is still
;       in R1.b0).
;
;   Pseudocode:
;       XOUT(XID 0x90) with lock id R1.b0   ; frees the lock
;
;   Registers modified : none
;   Registers preserved: all
;   Peak Cycles : 1 (one xout), hand-counted; not measured separately on
;                 hardware.
;******************************************************************************
m_spinlock_release  .macro
    xout    INT_SPIN_XID, &r1.b3, 1     ; release lock held in R1.b0
    .endm

;******************************************************************************
;   main: take the lock once, release it, halt.
;
;   Pseudocode:
;       clear R0-R29
;       m_spinlock_acquire              ; busy-wait until this core owns the lock
;       <critical section>
;       m_spinlock_release
;       halt
;
;   Registers modified : R0-R29 (cleared), then R1.b0 and R1.b3 (the macros)
;   Peak Cycles : 6 with a free lock and an empty critical section (zero,
;                 acquire 3, release 1, halt), hand-counted; unbounded while
;                 another core holds the lock.
;******************************************************************************
    .global main
    .sect   ".text"
main:
    ; Clear the register space before starting.
    zero    &r0, 120

    m_spinlock_acquire

    ;--------------------------------------------------------------------------
    ; Critical section: we now own SPINLOCK_ID. Access the shared resource here.
    ;--------------------------------------------------------------------------

    ; m_spinlock_release uses the lock id in R1.b0. If the critical section
    ; overwrites R1.b0, reload it (ldi r1.b0, SPINLOCK_ID) before releasing.
    m_spinlock_release

    halt

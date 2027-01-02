; Copyright (C) 2025 Texas Instruments Incorporated - http://www.ti.com/
;
; Redistribution and use in source and binary forms, with or without
; modification, are permitted provided that the following conditions
; are met:
;
; Redistributions of source code must retain the above copyright
; notice, this list of conditions and the following disclaimer.
;
; Redistributions in binary form must reproduce the above copyright
; notice, this list of conditions and the following disclaimer in the
; documentation and/or other materials provided with the
; distribution.
;
; Neither the name of Texas Instruments Incorporated nor the names of
; its contributors may be used to endorse or promote products derived
; from this software without specific prior written permission.
;
; THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
; "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
; LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
; A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
; OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
; SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
; LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
; DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
; THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
; (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
; OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
;
;     file:   macros.inc
;
;     brief:  PRU cycle-counter macros

M_ENABLE_PRU_CYCLE_COUNTER .macro
    lbco    &scratch, PRU_CTRL_CONST, 0, 4
    clr     scratch, scratch, 3
    sbco    &scratch, PRU_CTRL_CONST, 0, 4
    ldi32   scratch2, 0
    sbco    &scratch2, PRU_CTRL_CONST, PRU_CYCLCNT, 4
    set     scratch, scratch, 3
    sbco    &scratch, PRU_CTRL_CONST, 0, 4
  .endm

; Macro to reset cycle counter
M_RESET_CYCLCNT .macro
    ldi32   scratch2, 0
    sbco    &scratch2, PRU_CTRL_CONST, PRU_CYCLCNT, 4
    .endm

; Macro to read cycle counter
M_READ_CYCLCNT .macro dst
    lbco    &dst, PRU_CTRL_CONST, PRU_CYCLCNT, 4
    .endm

; Position counter maximum value (QPPR * 4 - 1)
QPOSMAX .set 3999

; set below to 1 to enable the firmware pulse loss detection 
PULSE_LOSS_DETECTION   .set    0

; set below to 1 to enable Z (index) pulse support. When enabled, the first A/B
; edge seen while Z is in its marker window (see Z_ACTIVE_LOW) becomes the "first
; index marker": its A/B transition is remembered (direction-normalised) and on
; every later revolution QPOS is reset on that same physical transition (0 forward,
; QPOSMAX reverse) while Z is in the window. At each marker QPOS is latched to
; Z_LATCH and the PRU-owned counter Z_CNT is incremented (the host only reads and
; diffs it); the PCEF counter is incremented if the latched QPOS is not the expected count.
; Z-only edges are timestamped but write no ring entry and never touch QPOS /
; LAST_DIR / phase error count. When 0 (default) Z is masked out of the change
; detect, so Z edges never wake the loop. Cannot be combined with
; PULSE_LOSS_DETECTION (see the guard below).
Z_PULSE_ENABLE         .set    0

; Z (index) polarity, only used when Z_PULSE_ENABLE is 1.
;   0 = Z idles low and pulses high at the index (index marker window = Z high)
;   1 = Z idles high and pulses low at the index (index marker window = Z low)
Z_ACTIVE_LOW           .set    1

; Z (index) pulse support and pulse-loss detection are mutually exclusive:
; both act on reverse (decrement) edges, so enabling both would misreport
; reverse edges. The assembler aborts the build here if both are set to 1.
    .if (Z_PULSE_ENABLE = 1) & (PULSE_LOSS_DETECTION = 1)
    .emsg "Error: Z_PULSE_ENABLE and PULSE_LOSS_DETECTION cannot both be 1 (see readme sections 8c/8d)"
    .endif
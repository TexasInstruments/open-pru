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
;     file:   main.asm
;
;     brief:  incremental encoder interface with max 4 MHz

    .include "memory.inc"
    .include "macros.inc"

    ; Required directives for CCS/makefile
    .retain
    .retainrefs
    .global     main
    .sect    ".text"

main:
    ; Initialize registers
    zero    &r0, 116                    ; Clear registers
    ldi32   DMEM0, DMEM0_BASE
    ldi     buffer_size, MAX_BUFFER     ; Set buffer size to 1 kB
    .if Z_PULSE_ENABLE
    ldi     A_B_Z_edge,A_B_Z_GPI_mask           ; A, B and Z are monitored
    .else
    ldi     A_B_Z_edge,A_B_ONLY_mask            ; Z not used: mask it out so Z edges never wake the loop
    .endif
    ldi     read_pos_speed_intr, READ_POS_SPEED_BUFF
    ldi     a_b_transition, 0
    mov     curr_gpi_sample, cur_sample
    and     curr_gpi_sample, curr_gpi_sample, A_B_Z_edge
    mov     prev_sample, curr_gpi_sample     ; Initialize previous sample

    ; Initialize A/B transition states
    qbbc    Curr_A_not_set0, curr_gpi_sample, A_SIGNAL_GPI
    SET     a_b_transition, a_b_transition, 1
Curr_A_not_set0:
    qbbc    Curr_B_not_set0, curr_gpi_sample, B_SIGNAL_GPI
    SET     a_b_transition, a_b_transition, 0
Curr_B_not_set0:

    ; Cache QPOSMAX in a dedicated register once at boot, so the hot-path
    ; overflow compares below don't pay for an ldi32 reload on every edge.
    ldi32   qposmax_reg, QPOSMAX

    ; Start high-speed capture routine
    M_RESET_CYCLCNT

capture:
capture_wrap:
    ; If PRU counter has saturated, reenable the counter
    lbco	&scratch, PRU_CTRL_CONST, 0, 4
    qbbs    skip_counter_reenable, scratch, 3
    M_RESET_CYCLCNT
	set 	scratch, scratch, 3
	sbco	&scratch, PRU_CTRL_CONST, 0, 4
skip_counter_reenable:

    ; Wait for signal change
    ; Load current state of A, B, Z signals into a register
    mov     curr_gpi_sample, cur_sample               ; Get current GPI states
    and     curr_gpi_sample, curr_gpi_sample, A_B_Z_edge ; Mask for GPI3(A), GPI4(B), GPI6(Z) for PRU0

    ; Compare with previous state
    qbeq    capture, curr_gpi_sample, prev_sample ; If no change in A,B,Z, keep polling

    ; Capture timestamp
    M_READ_CYCLCNT curr_ts
    M_RESET_CYCLCNT
    add     time_stamp, time_stamp, curr_ts
    mov     edge, curr_gpi_sample

    ; Update A/B transition register
    LSL     a_b_transition, a_b_transition, 2
    qbbc    Curr_A_not_set, curr_gpi_sample, A_SIGNAL_GPI
    SET     a_b_transition, a_b_transition, 1
Curr_A_not_set:
    qbbc    Curr_B_not_set, curr_gpi_sample, B_SIGNAL_GPI
    SET     a_b_transition, a_b_transition, 0
Curr_B_not_set:

    .if Z_PULSE_ENABLE
    ; Flag whether A or B (not only Z) changed on this pass, before prev_sample is overwritten
    xor     scratch, curr_gpi_sample, prev_sample
    and     z_real_edge, scratch.b0, A_B_ONLY_mask
    .endif

    ; Save current state
    mov     prev_sample, curr_gpi_sample

    .if Z_PULSE_ENABLE
    ; Z-only wakeup: time_stamp has already accumulated this interval above, so the next real
    ; A/B edge still records the correct delta. Skip the ring write so the host speed calculation
    ; only counts real A/B edges; QPOS / LAST_DIR / phase error stay untouched.
    qbeq    capture_wrap, z_real_edge, 0
    .endif

    ; Handle buffer wrap-around before writing, so buffer_addr stays in bounds
    qbgt    write_in_bounds, buffer_addr, buffer_size
    ldi     buffer_addr, 0
    ldi     READ_POS_BUFF, 0

write_in_bounds:
    sbbo    &time_stamp, DMEM0, buffer_addr, 4
    sbco    &buffer_addr, DMEM1, WRITE_PTR_OFFSET, 2

    add     buffer_addr, buffer_addr, 4
    add     READ_POS_BUFF, READ_POS_BUFF, 4

    ; Position counter update logic
    and     a_b_transition, a_b_transition, 0xf
    add     a_b_transition, a_b_transition, 0xf0
    lbco    &qpos_update, DMEM1, a_b_transition, 1

    ; Handle phase error (simultaneous A/B transition)
    qbne    no_phase_err1, qpos_update, 3
    lbco    &scratch2, DMEM1, PHASE_ERR_CNT_OFFSET, 4
    add     scratch2, scratch2, 1
    sbco    &scratch2, DMEM1, PHASE_ERR_CNT_OFFSET, 4
    sbco    &QPOS, DMEM1, CH_POS_OFFSET, 4
    qba     capture_wrap
no_phase_err1:
    .if Z_PULSE_ENABLE
    ; ---- Z (index) marker handling: only for a real A/B edge while Z is high ----
    .if Z_ACTIVE_LOW
    qbbs    no_z_marker, curr_gpi_sample, Z_SIGNAL_GPI   ; Z idles high: marker window is Z low
    .else
    qbbc    no_z_marker, curr_gpi_sample, Z_SIGNAL_GPI   ; Z idles low: marker window is Z high
    .endif
    qbne    z_check_marker, z_locked, 0

    ; First index marker: lock this physical transition. a_b_transition holds the
    ; transition seen in the current direction; compute the nibble-swapped mirror
    ; (the same physical edge traversed the other way) for the opposite direction.
    ldi     z_locked, 1
    and     scratch, a_b_transition, 0xf        ; t = prev<<2 | cur
    lsr     scratch2, scratch, 2                ; prev
    and     scratch, scratch, 3                 ; cur
    lsl     scratch, scratch, 2
    or      scratch, scratch, scratch2          ; mirror = cur<<2 | prev
    add     scratch, scratch, 0xf0              ; same LUT-offset form as a_b_transition
    qbeq    z_lock_fwd, qpos_update, 1
    mov     z_marker_rev, a_b_transition
    mov     z_marker_fwd, scratch
    qba     z_apply
z_lock_fwd:
    mov     z_marker_fwd, a_b_transition
    mov     z_marker_rev, scratch
    qba     z_apply                             ; no PCEF check on the very first marker

z_check_marker:
    ; Locked: this edge is the marker only if it is the locked transition (or its mirror)
    qbeq    z_is_marker, a_b_transition, z_marker_fwd
    qbne    no_z_marker, a_b_transition, z_marker_rev
z_is_marker:
    ; PCEF: latched QPOS must be exactly QPOSMAX before a forward marker, 0 before a reverse marker
    qbeq    z_exp_rev, qpos_update, 2
    qbeq    z_apply, QPOS, qposmax_reg
    qba     z_pcef_set
z_exp_rev:
    qbeq    z_apply, QPOS, 0
z_pcef_set:
    ; PCEF is a PRU-owned u32 counter (single-writer rule, same as Z_CNT and
    ; PHASE_ERR_CNT): the PRU increments it and never reads it for logic, the
    ; host only reads and diffs it. Unlike a sticky flag, no PCEF event can be
    ; lost to a host clear, because the host never writes this field.
    lbco    &scratch2, DMEM1, PCEF_OFFSET, 4
    add     scratch2, scratch2, 1
    sbco    &scratch2, DMEM1, PCEF_OFFSET, 4
z_apply:
    sbco    &QPOS, DMEM1, Z_LATCH_OFFSET, 4     ; latch QPOS at the index marker
    ; Marker counter, written after the latch so a new count always has a valid latch behind it.
    ; The host only reads and diffs it (like the phase-error counter); it never writes it.
    lbco    &scratch2, DMEM1, Z_CNT_OFFSET, 4
    add     scratch2, scratch2, 1
    sbco    &scratch2, DMEM1, Z_CNT_OFFSET, 4
    qbeq    z_reset_rev, qpos_update, 2
    ldi     QPOS, 0                             ; forward: reset to 0
    qba     z_reset_done
z_reset_rev:
    mov     QPOS, qposmax_reg                   ; reverse: reset to QPOSMAX
z_reset_done:
    sbco    &QPOS, DMEM1, CH_POS_OFFSET, 4
    sbco    &qpos_update, DMEM1, LAST_DIR_OFFSET, 1
    qba     capture_wrap
no_z_marker:
    .endif
    ; Handle increment/decrement based on direction
    qbbc    no_increment, qpos_update, 0
    add     QPOS, QPOS, 1
    qbge    no_qpos_overflow, QPOS, qposmax_reg    ; jump if qposmax_reg >= QPOS (QPOS <= QPOSMAX)
    ldi     QPOS, 0
no_qpos_overflow:
    sbco    &QPOS, DMEM1, CH_POS_OFFSET, 4
    sbco    &qpos_update, DMEM1, LAST_DIR_OFFSET, 1
    qba     capture_wrap
no_increment:
    qbbc    no_decrement, qpos_update, 1
    sub     QPOS, QPOS, 1
    .if  PULSE_LOSS_DETECTION
    lbco    &scratch2, DMEM1, PULSE_LOSS_OFFSET, 4
    add     scratch2, scratch2, 1
    sbco    &scratch2, DMEM1, PULSE_LOSS_OFFSET, 4
    .endif 
    fill &scratch2, 4
    qbne    no_qpos_underflow, QPOS, scratch2   ; only reload if result is exactly 0xFFFFFFFF (true underflow)
    mov QPOS, qposmax_reg
no_qpos_underflow:
no_decrement:
    sbco    &QPOS, DMEM1, CH_POS_OFFSET, 4
    sbco    &qpos_update, DMEM1, LAST_DIR_OFFSET, 1

    ; Check for slow mode transition
    qbbc    capture_wrap, r31, 30

capture_slow:
    halt    ; Halt PRU when in slow mode

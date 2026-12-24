; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2024-2026 Texas Instruments Incorporated - http://www.ti.com/

;***************************************************************************************
;   File:     main.asm
;
;   Brief:    mirror_input example assembly file (asm) that mirrors input signals to output pins
;
;***************************************************************************************

; CCS/makefile specific settings
    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main
    .sect       ".text"
    
;********
;* MAIN *
;********

EPWM_SIGNAL    .set    2   ;EPWM signal comes in on GPI2
CMP_SIGNAL     .set    0   ;CMP signal comes in on GPI0
ICL_SIGNAL     .set    1   ;ICL signal goes out on GPO1

main:
    ; check GPI0 and set/clear GPO1 based on it
    ; EPWM signal is coming in on GPI2
    ; clear all of r0-r30 so all PRU0 GPOs (including GPO1) start at low
    zero &r0,124

; PEAK cycles: once wbs/wbc sees the new EPWM level, the loop runs qbbs -> set/clr -> qba
; (3 cycles = 15 ns at 200 MHz) before arming the opposite wait, plus up to 1 cycle (5 ns)
; of edge sampling jitter, giving a firmware loop bound of 4 cycles = 20 ns at 200 MHz.
; This is the firmware instruction-count bound, not a guaranteed pin-level limit.
; Registers on the hot path: r31 (GPI), r30 (GPO).
high_pulse:
    ; when EPWM becomes high, copy input -> output
    ; note: if EPWM is already high at startup, this wait completes immediately
    wbs r31, EPWM_SIGNAL
    ; move CMP input to ICL output
    ; CMP is read one cycle after the EPWM level is seen: keep CMP stable around the edge
    qbbs bit_set0, r31,CMP_SIGNAL
bit_clear0:
    clr  r30, r30, ICL_SIGNAL
    qba  low_pulse
bit_set0:
    set  r30, r30, ICL_SIGNAL

low_pulse:
    ; when EPWM becomes low, again copy input -> output
    wbc r31, EPWM_SIGNAL
    ; move CMP input to ICL output (read one cycle after the EPWM level is seen)
    qbbs bit_set1, r31,CMP_SIGNAL
bit_clear1:
    clr  r30, r30, ICL_SIGNAL
    qba  high_pulse
bit_set1:
    set  r30, r30, ICL_SIGNAL
    qba high_pulse

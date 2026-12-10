; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2024-2025 Texas Instruments Incorporated - http://www.ti.com/

;*************************************************************************
;   File:     main.asm
;
;   Brief:    IEP EDIO benchmark. Measures output/input latency of PRU GPO/GPI
;             against IEP0 EDIO (DATA_OUT / DATA_IN_RAW), EDIO swap turnaround,
;             and register access cost. Same code runs on PRU0 or PRU1.
;
;   Source of design: edio_plan.md (sections 2-8). Facts labeled [OBSERVED]
;   in the plan. Labels below: [ASSUMPTION], [UNCERTAIN], [FIXME].
;
;   Steps to build :
;   - Using ccs:
;             - Import pru project to ccs workspace
;             - main.asm file gets copied to ccs workspace
;             - Modify main.asm file
;             - Build the pru project; .out and .h files get generated
;   - Using makefile:
;             - make pru            (in the project directory)
;
;   Results: local data RAM via c24, offset 0, little-endian words.
;            Header (5 words): magic, version, samples, mode, done.
;            Then 14 records of 6 words: min, max, sum_lo, sum_hi, n_ok,
;            n_timeout.
;            Record order: CAL, A_rise, A_fall, B_rise, B_fall, C_rise, C_fall,
;            D_rise, D_fall, S_fwd, S_back, COST_SBCO_DATA_OUT,
;            COST_LBCO_DATA_IN_RAW, EDIO_POLL_PERIOD.
;
;   Register map (fixed; plan section 4.4, plus deviations noted):
;     r0       zero (never written after init)
;     r1       EXP value = 3 (SW_DATA_OUT_UP | OUTVALID_OVR_EN)
;     r2       t0            r3   t1         r4   delta
;     r5       poll counter  r6   sample counter
;     r7       OFF_DATA_OUT  (0x310)         r8   OFF_DATA_OUT_EN (0x314)
;     r9       OFF_DATA_IN_RAW (0x30C)       r10  OFF_EXP (0x318)
;     r11      DATA_OUT image, C path (1<<28)     [plan: "hi" image]
;     r12      DATA_OUT image, D path (1<<29)     [plan: "lo" image]
;     r13      DATA_OUT_EN normal  (28,29 driven; 30,31 HiZ) = 0xC0000000
;     r14      DATA_OUT_EN swapped (28,31 driven; 29,30 HiZ) = 0x60000000
;     r15      current record offset in c24
;     r16-r21  accumulators: min, max, sum_lo, sum_hi, n_ok, n_timeout
;     r22      CAL min
;     r23      DATA_IN_RAW read value
;     r24      DATA_OUT image for S_fwd (1<<31)   [added; plan used no r24]
;     r25      poll timeout flag (1 = timed out) [added; plan MAC unused]
;     r30      GPO               r31  GPI
;   The plan's r22 "CAL min" is kept. Register r0 zero replaces plan "scratch".
;
;   Cycle hand-counts are in the macro headers. [ASSUMPTION] they are estimates
;   until measured on hardware (FIXME AI-6/AI-8).
;
;   OPEN ACTION ITEMS (plan section 7). Each is a FIXME at its code line.
;     AI-1   SW_DATA_OUT_UP: one EXP write enough, or one per DATA_OUT write?
;            OUTPUT_UPDATE_MODE 1 used (safe default). Test with BRINGUP.
;     AI-2   DATA_OUT/DATA_IN_RAW bits: [31:28] or [3:0]? TRM inconsistent
;            (TRM 1103744). Benchmark uses [31:28]. Test with BRINGUP_SET 0/1.
;     AI-3   Per-pin direction via DATA_OUT_EN (BIDI_MODE note, TRM 1103430).
;            Paths B and D and swap S test this.
;     AI-4   Pin assignments are placeholders. Update with the customer EVM and
;            SysConfig pinmux.
;     AI-5   CYCLECOUNT saturates at ~12.9 s (333 MHz), no wrap. Re-arm per
;            case.
;     AI-6   Check CAL record on hardware. Expected constant.
;     AI-7   Set PRU core clock to 333 MHz in SysConfig (not set in code).
;     AI-8   1 s bring-up delay is a hand count. Check with a stopwatch.
;     AI-9   Pad pull setting for HiZ inputs during a swap (not set in code).
;     AI-10  The PRU not selected by BENCH_CORE stays disabled (host side,
;            mcuplus/iep_edio_example.c). If it runs, it fights over DIGIO.
;   Also open: [UNCERTAIN] ADC carry after ADD and MIN/MAX signedness (m_acc).
;   Also open: simulator run not done (DIGIO not modelled; see readme).
;
;*************************************************************************

; CCS/makefile specific settings
    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main
    .sect       ".text"

; File includes (same set the repo examples use; path set by pru_rules.mak)
    .include "icss_regs.inc"
    .include "icss_constant_defines.inc"

;*************************************************************************
;* Settings                                                              *
;*************************************************************************

; Bring-up mode: 1 = toggle pins every ~1 s for a multimeter, skip benchmark.
BRINGUP         .set    0
; BRINGUP_SET: 0 = DATA_OUT[31:28], 1 = DATA_OUT[3:0], 2 = GPO_A and GPO_B.
BRINGUP_SET     .set    0
; Output update mode: 0 = write EXP once at init. 1 = write EXP after every
; DATA_OUT write (default, safe choice).
OUTPUT_UPDATE_MODE .set 1

BENCH_SAMPLES   .set    1024
GAP_LOOP        .set    500          ; 500 x 2-cycle loop = ~1000 cycles gap
POLL_ITER       .set    4000         ; x8 unrolled GPI checks per round
RES_END         .set    360          ; results area bytes cleared

; Pin assignment. Placeholders until the customer names the EVM.
GPO_A           .set    0            ; PRU GPO (r30)
GPI_A           .set    1            ; PRU GPI (r31)
GPO_B           .set    2            ; PRU GPO (r30)
GPI_C           .set    3            ; PRU GPI (r31)
EDIO_C_OUT      .set    28           ; EDIO output (DATA_OUT)
EDIO_D_OUT      .set    29           ; EDIO output (DATA_OUT)
EDIO_B_IN       .set    30           ; EDIO input (DATA_IN_RAW)
EDIO_D_IN       .set    31           ; EDIO input (DATA_IN_RAW)
; FIXME AI-4: pin assignments above are placeholders. Update them when the
; customer names the EVM, then update the SysConfig pinmux to match.

; DIGIO registers: IEP0 base + 0x300 (block index 3). Offset > 255, so it is
; loaded into a register (plan 2.2). Shared include is not edited.
IEP_DIGIO_BLK_OFFSET .set 0x300
; FIXME AI-2: bit mapping [31:28] vs [3:0] is inconsistent in the TRM
; (TRM 1103744). This code uses [31:28] for the benchmark.

; Bring-up delay: 1 s at 333 MHz = 333333333 cycles. Loop is 2 cycles.
; FIXME AI-8: check against a stopwatch (10 toggles ~ 10 s).
; FIXME AI-7: core clock must be 333 MHz (SysConfig coreClk). Not set here.
BRINGUP_DELAY_ITER .set 166666666

; Expected records. Result header + records.
HDR_MAGIC       .set    0xED10BE0C
HDR_VERSION     .set    1
REC_SIZE        .set    24           ; 6 words
REC_BASE        .set    20           ; header is 5 words

;*************************************************************************
;* Macros                                                                *
;*************************************************************************

;*************************************************************************
; m_rearm
;   Description: re-arm CYCLECOUNT outside timed windows. Clears
;     COUNTER_ENABLE, zeroes CYCLE, sets COUNTER_ENABLE. ENABLE is kept.
;   PEAK cycles: [ASSUMPTION] ~12 (3 lbco/sbco pairs plus 2 ALU ops).
;   Parameters: none.
;   Registers modified: r3.
;   Returns: none.
;   Pseudo code: CTRL = CTRL & ~8; CYCLE = 0; CTRL = CTRL | 8
;   FIXME AI-5: CYCLECOUNT saturates at 0xFFFFFFFF (~12.9 s at 333 MHz).
;     Each case re-arms, so one case must stay under the limit.
;*************************************************************************
m_rearm .macro
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x00, 4
    clr     r3, r3, 3
    sbco    &r3, ICSS_PRU_CTRL_CONST, 0x00, 4
    sbco    &r0, ICSS_PRU_CTRL_CONST, 0x0C, 4
    set     r3, r3, 3
    sbco    &r3, ICSS_PRU_CTRL_CONST, 0x00, 4
    .endm

;*************************************************************************
; m_wait_r31_hi / m_wait_r31_lo
;   Description: poll R31 bit BIT until it is 1 (hi) or 0 (lo). Unrolled x8.
;     On success r25 = 0. On timeout (POLL_ITER rounds) r25 = 1.
;   PEAK cycles: [ASSUMPTION] 8 per round + 2 loop; ~8 per checked bit.
;   Parameters: BIT (R31 bit number, 0-31).
;   Registers modified: r5, r25.
;   Returns: r25 = 0 success, 1 timeout.
;   Pseudo code: for n in 1..POLL_ITER: if R31[BIT] == target, return ok;
;     return timeout
;   FIXME AI-9: HiZ input pad pull setting not set in code.
;*************************************************************************
m_wait_r31_hi .macro BIT
    ldi     r5, POLL_ITER
    ldi     r25, 1
wh?:
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    qbbs    wok?, r31, BIT
    sub     r5, r5, 1
    qbne    wh?, r5, 0
    qba     wend?
wok?:
    ldi     r25, 0
wend?:
    .endm

;*************************************************************************
; m_wait_r31_lo
;   Description: poll R31 bit BIT until it is 1 (hi) or 0 (lo). Unrolled x8.
;     On success r25 = 0. On timeout (POLL_ITER rounds) r25 = 1.
;   PEAK cycles: [ASSUMPTION] 8 per round + 2 loop; ~8 per checked bit.
;   Parameters: BIT (R31 bit number, 0-31).
;   Registers modified: r5, r25.
;   Returns: r25 = 0 success, 1 timeout.
;   Pseudo code: for n in 1..POLL_ITER: if R31[BIT] == target, return ok;
;     return timeout
;   FIXME AI-9: HiZ input pad pull setting not set in code.
;*************************************************************************
m_wait_r31_lo .macro BIT
    ldi     r5, POLL_ITER
    ldi     r25, 1
wl?:
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    qbbc    wok?, r31, BIT
    sub     r5, r5, 1
    qbne    wl?, r5, 0
    qba     wend?
wok?:
    ldi     r25, 0
wend?:
    .endm

;*************************************************************************
; m_wait_din_hi / m_wait_din_lo
;   Description: poll DATA_IN_RAW bit BIT until 1 (hi) or 0 (lo). One lbco per
;     check. Plan 4.2 EDIO poll.
;   PEAK cycles: [ASSUMPTION] lbco + qbbX + sub + qbne per check; measured
;     period is EDIO_POLL_PERIOD (record 13).
;   Parameters: BIT (DATA_IN_RAW bit, 0-31).
;   Registers modified: r5, r23, r25.
;   Returns: r25 = 0 success, 1 timeout.
;   Pseudo code: loop POLL_ITER*8: r23 = DATA_IN_RAW; if r23[BIT] == target, ok
;*************************************************************************
m_wait_din_hi .macro BIT
    ldi     r5, POLL_ITER * 8
    ldi     r25, 1
wdh?:
    lbco    &r23, ICSS_IEP_CONST, r9, 4
    qbbs    wdok?, r23, BIT
    sub     r5, r5, 1
    qbne    wdh?, r5, 0
    qba     wdend?
wdok?:
    ldi     r25, 0
wdend?:
    .endm

;*************************************************************************
; m_wait_din_lo
;   Description: poll DATA_IN_RAW bit BIT until 1 (hi) or 0 (lo). One lbco per
;     check. Plan 4.2 EDIO poll.
;   PEAK cycles: [ASSUMPTION] lbco + qbbX + sub + qbne per check; measured
;     period is EDIO_POLL_PERIOD (record 13).
;   Parameters: BIT (DATA_IN_RAW bit, 0-31).
;   Registers modified: r5, r23, r25.
;   Returns: r25 = 0 success, 1 timeout.
;   Pseudo code: loop POLL_ITER*8: r23 = DATA_IN_RAW; if r23[BIT] == target, ok
;*************************************************************************
m_wait_din_lo .macro BIT
    ldi     r5, POLL_ITER * 8
    ldi     r25, 1
wdl?:
    lbco    &r23, ICSS_IEP_CONST, r9, 4
    qbbc    wdok?, r23, BIT
    sub     r5, r5, 1
    qbne    wdl?, r5, 0
    qba     wdend?
wdok?:
    ldi     r25, 0
wdend?:
    .endm

;*************************************************************************
; m_gap
;   Description: fixed idle gap between samples, outside timed windows.
;   PEAK cycles: [ASSUMPTION] GAP_LOOP * 2 + 1 (~1000).
;   Parameters: none (GAP_LOOP symbol).
;   Registers modified: r5.
;   Returns: none.
;   Pseudo code: for i in 0..GAP_LOOP: nop-like decrement loop
;*************************************************************************
m_gap .macro
    ldi     r5, GAP_LOOP
gp?:
    sub     r5, r5, 1
    qbne    gp?, r5, 0
    .endm

;*************************************************************************
; m_dout_update
;   Description: SW_DATA_OUT_UP strobe (EXP write) after a DATA_OUT write.
;     Only in OUTPUT_UPDATE_MODE 1. Mode 0 emits nothing.
;   PEAK cycles: [ASSUMPTION] 1 sbco when mode 1, 0 when mode 0.
;   Parameters: none (OUTPUT_UPDATE_MODE symbol).
;   Registers modified: none (uses r1 = 3, r10 = OFF_EXP).
;   Returns: none.
;   Pseudo code: if OUTPUT_UPDATE_MODE: EXP = 3
;   FIXME AI-1: is one EXP write at init enough, or is it needed after each
;     DATA_OUT write? TRM does not say. Test with bring-up mode 0 and 1.
;*************************************************************************
m_dout_update .macro
    .if OUTPUT_UPDATE_MODE
    sbco    &r1, ICSS_IEP_CONST, r10, 4
    .endif
    .endm

;*************************************************************************
; m_init_rec
;   Description: reset the accumulators for a new record.
;   PEAK cycles: [ASSUMPTION] 6.
;   Parameters: none.
;   Registers modified: r16-r21.
;   Returns: none.
;   Pseudo code: min = 0xFFFFFFFF; max = sum_lo = sum_hi = n_ok = n_timeout = 0
;*************************************************************************
m_init_rec .macro
    ldi32   r16, 0xFFFFFFFF
    mov     r17, r0
    mov     r18, r0
    mov     r19, r0
    mov     r20, r0
    mov     r21, r0
    .endm

;*************************************************************************
; m_store_rec
;   Description: write the six accumulators to c24 at r15, advance r15.
;   PEAK cycles: [ASSUMPTION] 2 (sbco 24 bytes + add).
;   Parameters: none.
;   Registers modified: r15.
;   Returns: none.
;   Pseudo code: DMEM[r15 .. r15+23] = r16..r21; r15 += 24
;*************************************************************************
m_store_rec .macro
    sbco    &r16, ICSS_DMEM0_CONST, r15, 24
    add     r15, r15, REC_SIZE
    .endm

;*************************************************************************
; m_acc
;   Description: add one sample (delta in r4) to the accumulators.
;   PEAK cycles: [ASSUMPTION] 5.
;   Parameters: none (delta in r4).
;   Registers modified: r16-r20.
;   Returns: none.
;   Pseudo code: min = min(min, r4); max = max(max, r4); sum += r4; n_ok++
;   [UNCERTAIN] ADC carry-in after ADD: the carry-out rule is not stated in the
;     docs_ai references read so far. Verify in the simulator.
;   [UNCERTAIN] MIN/MAX signedness not stated in references. Deltas are small.
;*************************************************************************
m_acc .macro
    min     r16, r16, r4
    max     r17, r17, r4
    add     r18, r18, r4
    adc     r19, r19, 0
    add     r20, r20, 1
    .endm

;*************************************************************************
; m_gpo_case_hi
;   Description: GPO PIN drives 0 then 1; time until R31 RXBIT goes 1.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: PIN (GPO bit), RXBIT (R31 bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: clr PIN; wait RXBIT=0; gap; t0; set PIN; wait RXBIT=1; t1
;*************************************************************************

m_gpo_case_hi .macro PIN, RXBIT
    clr     r30, r30, PIN
    m_wait_r31_lo RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    set     r30, r30, PIN
    m_wait_r31_hi RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_gpo_case_lo
;   Description: GPO PIN drives 1 then 0; time until R31 RXBIT goes 0.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: PIN (GPO bit), RXBIT (R31 bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: set PIN; wait RXBIT=1; gap; t0; clr PIN; wait RXBIT=0; t1
;*************************************************************************

m_gpo_case_lo .macro PIN, RXBIT
    set     r30, r30, PIN
    m_wait_r31_hi RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    clr     r30, r30, PIN
    m_wait_r31_lo RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_gpo_din_case_hi
;   Description: As m_gpo_case_hi, receiver is DATA_IN_RAW bit RXBIT.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: PIN (GPO bit), RXBIT (DATA_IN_RAW bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: clr PIN; wait din=0; gap; t0; set PIN; wait din=1; t1
;*************************************************************************

m_gpo_din_case_hi .macro PIN, RXBIT
    clr     r30, r30, PIN
    m_wait_din_lo RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    set     r30, r30, PIN
    m_wait_din_hi RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_gpo_din_case_lo
;   Description: As m_gpo_case_lo, receiver is DATA_IN_RAW bit RXBIT.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: PIN (GPO bit), RXBIT (DATA_IN_RAW bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: set PIN; wait din=1; gap; t0; clr PIN; wait din=0; t1
;*************************************************************************

m_gpo_din_case_lo .macro PIN, RXBIT
    set     r30, r30, PIN
    m_wait_din_hi RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    clr     r30, r30, PIN
    m_wait_din_lo RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_dout_r31_hi
;   Description: write IDLE_REG then ACT_REG to DATA_OUT; time R31 edge.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: IDLE_REG, ACT_REG (register images), RXBIT (receiver bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: write idle; wait R31=0; gap; t0; write act; wait R31=1; t1
;   FIXME AI-3: per-pin direction via DATA_OUT_EN (BIDI note, TRM 1103430).
;*************************************************************************
m_dout_r31_hi .macro IDLE_REG, ACT_REG, RXBIT
    sbco    &IDLE_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_r31_lo RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &ACT_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_r31_hi RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_dout_r31_lo
;   Description: write IDLE_REG then ACT_REG to DATA_OUT; time R31 edge.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: IDLE_REG, ACT_REG (register images), RXBIT (receiver bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: write idle; wait R31=1; gap; t0; write act; wait R31=0; t1
;   FIXME AI-3: per-pin direction via DATA_OUT_EN (BIDI note, TRM 1103430).
;*************************************************************************
m_dout_r31_lo .macro IDLE_REG, ACT_REG, RXBIT
    sbco    &IDLE_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_r31_hi RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &ACT_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_r31_lo RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_dout_din_hi
;   Description: write IDLE_REG then ACT_REG to DATA_OUT; time din edge.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: IDLE_REG, ACT_REG (register images), RXBIT (receiver bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: write idle; wait din=0; gap; t0; write act; wait din=1; t1
;   FIXME AI-3: per-pin direction via DATA_OUT_EN (BIDI note, TRM 1103430).
;*************************************************************************
m_dout_din_hi .macro IDLE_REG, ACT_REG, RXBIT
    sbco    &IDLE_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_din_lo RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &ACT_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_din_hi RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_dout_din_lo
;   Description: write IDLE_REG then ACT_REG to DATA_OUT; time din edge.
;   PEAK cycles: [ASSUMPTION] hand-count of window; measure on hardware.
;   Parameters: IDLE_REG, ACT_REG (register images), RXBIT (receiver bit)
;   Registers modified: r2, r3, r4, r5, r16-r21, r23, r25
;   Returns: sample accumulated, or timeout counted
;   Pseudo code: write idle; wait din=1; gap; t0; write act; wait din=0; t1
;   FIXME AI-3: per-pin direction via DATA_OUT_EN (BIDI note, TRM 1103430).
;*************************************************************************
m_dout_din_lo .macro IDLE_REG, ACT_REG, RXBIT
    sbco    &IDLE_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_din_hi RXBIT
    m_gap
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &ACT_REG, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_wait_din_lo RXBIT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    gto?, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     gdone?
gto?:
    add     r21, r21, 1
gdone?:
    .endm


;*************************************************************************
; m_delay
;   Description: ~1 s delay at 333 MHz for bring-up. Bring-up only.
;   PEAK cycles: [ASSUMPTION] BRINGUP_DELAY_ITER * 2 (~1 s at 333 MHz).
;   Parameters: none (BRINGUP_DELAY_ITER symbol).
;   Registers modified: r3.
;   Returns: none.
;   Pseudo code: for i in BRINGUP_DELAY_ITER: i--
;   FIXME AI-8: hand count. Check with a stopwatch (10 toggles ~ 10 s).
;*************************************************************************
m_delay .macro
    ldi32   r3, BRINGUP_DELAY_ITER
bd?:
    sub     r3, r3, 1
    qbne    bd?, r3, 0
    .endm

;*************************************************************************
;* Main                                                                  *
;*************************************************************************

main:

init:
; 1. Zero registers r0-r30. Sets R30 = 0 before pinmux is applied.
    ZERO    &r0, 124
; Constant 3 for EXP writes. r1 stays 3.
    ldi     r1, 3
; DATA_OUT_EN and image constants.
    ldi32   r13, 0xC0000000     ; normal: 28,29 driven; 30,31 HiZ
    ldi32   r14, 0x60000000     ; swapped: 28,31 driven; 29,30 HiZ
    ldi32   r11, 0x10000000     ; C image: bit 28
    ldi32   r12, 0x20000000     ; D image: bit 29
    ldi32   r24, 0x80000000     ; S_fwd image: bit 31

; 2. Sync IEP clock: ICSS_CFG_IEPCLK bit 0 = 1 (core clock, bridge bypassed).
; Must come before any IEP access. [OBSERVED, plan 2.4]
    ldi     r2, 1
    sbco    &r2.b0, ICSS_CFG_CONST, ICSS_CFG_IEPCLK, 1

; 3. DIGIO offset registers (outside every timed window).
    ldi     r7, IEP_DIGIO_BLK_OFFSET + ICSS_IEP_DIGIO_DATA_OUT_REG
    ldi     r8, IEP_DIGIO_BLK_OFFSET + ICSS_IEP_DIGIO_DATA_OUT_EN_REG
    ldi     r9, IEP_DIGIO_BLK_OFFSET + ICSS_IEP_DIGIO_DATA_IN_RAW_REG
    ldi     r10, IEP_DIGIO_BLK_OFFSET + ICSS_IEP_DIGIO_EXP_REG

; 4. DATA_OUT = 0.
    sbco    &r0, ICSS_IEP_CONST, r7, 4

; 5. EXP = 3 (OUTVALID_OVR_EN | SW_DATA_OUT_UP), TRM 108414-108418.
    sbco    &r1, ICSS_IEP_CONST, r10, 4

; 6. DATA_OUT_EN normal: 30,31 HiZ (inputs); 28,29 driven.
    sbco    &r13, ICSS_IEP_CONST, r8, 4

; 7. Clear results area (c24). Header and records are written after.
    ZERO    &r16, 24
    ldi     r15, 0
    ldi     r2, RES_END                 ; limit in a register (OP(255) range)
clr_loop:
    sbco    &r16, ICSS_DMEM0_CONST, r15, 24
    add     r15, r15, 24
    qbgt    clr_loop, r15, r2

; Records start after the header.
    ldi     r15, REC_BASE

; Header with done = 0.
    ldi32   r2, HDR_MAGIC
    sbco    &r2, ICSS_DMEM0_CONST, 0, 4
    ldi     r2, HDR_VERSION
    sbco    &r2, ICSS_DMEM0_CONST, 4, 4
    ldi     r2, BENCH_SAMPLES
    sbco    &r2, ICSS_DMEM0_CONST, 8, 4
    ldi     r2, OUTPUT_UPDATE_MODE
    sbco    &r2, ICSS_DMEM0_CONST, 12, 4
    ldi     r2, 0
    sbco    &r2, ICSS_DMEM0_CONST, 16, 4

; 8. Wait for inputs to settle at idle (bounded: one gap).
    m_gap

    .if BRINGUP
; ---------------- Bring-up: toggle pins for a multimeter ----------------
; FIXME AI-1: with OUTPUT_UPDATE_MODE 0, toggling DATA_OUT only works if one
; EXP write at init is enough. Test both modes.
    .if BRINGUP_SET = 0
    sbco    &r0, ICSS_IEP_CONST, r8, 4      ; EN = 0: all pins driven
bu0_loop:
    ldi32   r2, 0xF0000000
    sbco    &r2, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_delay
    sbco    &r0, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_delay
    qba     bu0_loop
    .elseif BRINGUP_SET = 1
    sbco    &r0, ICSS_IEP_CONST, r8, 4      ; EN = 0: all pins driven
bu1_loop:
    ldi     r2, 0x0F                        ; FIXME AI-2: test [3:0]
    sbco    &r2, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_delay
    sbco    &r0, ICSS_IEP_CONST, r7, 4
    m_dout_update
    m_delay
    qba     bu1_loop
    .else
bu2_loop:
    ldi     r30, 0x05                       ; GPO_A (bit 0) + GPO_B (bit 2)
    m_delay
    ldi     r30, 0x00
    m_delay
    qba     bu2_loop
    .endif
    .else

; ---------------- Benchmark ----------------
; Each case: re-arm, init record, sample loop, store record.

; CAL (record 0): back-to-back cycle reads. r22 stays 0 here.
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
cal_loop:
; FIXME AI-6: check CAL on hardware. Should be constant (local CTRL block).
; Cycle hand-count: lbco (window 1) + lbco (window 2) ~ 2-4 cycles.
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sub     r4, r3, r2
    m_acc
    sub     r6, r6, 1
    qbne    cal_loop, r6, 0
    m_store_rec
    mov     r22, r16                        ; CAL min for later cases

; A_rise (1): PRU GPO_A -> PRU GPI_A
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
a_rise_loop:
    m_gpo_case_hi GPO_A, GPI_A
    sub     r6, r6, 1
    qbne    a_rise_loop, r6, 0
    m_store_rec

; A_fall (2)
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
a_fall_loop:
    m_gpo_case_lo GPO_A, GPI_A
    sub     r6, r6, 1
    qbne    a_fall_loop, r6, 0
    m_store_rec

; B_rise (3): PRU GPO_B -> EDIO 30 (input)
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
b_rise_loop:
    m_gpo_din_case_hi GPO_B, EDIO_B_IN
    sub     r6, r6, 1
    qbne    b_rise_loop, r6, 0
    m_store_rec

; B_fall (4)
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
b_fall_loop:
    m_gpo_din_case_lo GPO_B, EDIO_B_IN
    sub     r6, r6, 1
    qbne    b_fall_loop, r6, 0
    m_store_rec

; C_rise (5): EDIO 28 (output) -> PRU GPI_C
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
c_rise_loop:
    m_dout_r31_hi r0, r11, GPI_C
    sub     r6, r6, 1
    qbne    c_rise_loop, r6, 0
    m_store_rec

; C_fall (6)
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
c_fall_loop:
    m_dout_r31_lo r11, r0, GPI_C
    sub     r6, r6, 1
    qbne    c_fall_loop, r6, 0
    m_store_rec

; D_rise (7): EDIO 29 (output) -> EDIO 31 (input)
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
d_rise_loop:
    m_dout_din_hi r0, r12, EDIO_D_IN
    sub     r6, r6, 1
    qbne    d_rise_loop, r6, 0
    m_store_rec

; D_fall (8)
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
d_fall_loop:
    m_dout_din_lo r12, r0, EDIO_D_IN
    sub     r6, r6, 1
    qbne    d_fall_loop, r6, 0
    m_store_rec

; S_fwd (9): swap, 29 -> 31. Start: 29 driven low, 31 HiZ.
; FIXME AI-9: 31 may float while HiZ. Pad pull setting not set here.
; FIXME AI-3: confirms per-pin direction via DATA_OUT_EN.
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
s_fwd_loop:
; Reset (untimed): DATA_OUT = 0 first, then EN normal -> line low.
    sbco    &r0, ICSS_IEP_CONST, r7, 4
    sbco    &r13, ICSS_IEP_CONST, r8, 4
    m_dout_update
    m_wait_din_lo EDIO_D_OUT         ; wait for 29 low
    m_gap
; Arm (untimed): DATA_OUT bit 31 = 1. Pin 31 is HiZ, so no effect on line.
    sbco    &r24, ICSS_IEP_CONST, r7, 4
    m_dout_update
; Timed window: t0; EN swapped (31 drives high); poll 29 high; t1.
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &r14, ICSS_IEP_CONST, r8, 4
    m_wait_din_hi EDIO_D_OUT
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    s_fwd_to, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     s_fwd_done
s_fwd_to:
    add     r21, r21, 1
s_fwd_done:
    sub     r6, r6, 1
    qbne    s_fwd_loop, r6, 0
    m_store_rec

; S_back (10): swap, 31 -> 29. Start: 31 driven low, 29 HiZ.
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
s_back_loop:
; Reset (untimed): DATA_OUT = 0, then EN swapped (31 driven low, 29 HiZ).
    sbco    &r0, ICSS_IEP_CONST, r7, 4
    sbco    &r14, ICSS_IEP_CONST, r8, 4
    m_dout_update
    m_wait_din_lo EDIO_D_IN          ; wait for 31 low
    m_gap
; Arm (untimed): DATA_OUT bit 29 = 1. Pin 29 is HiZ, so no effect.
    sbco    &r12, ICSS_IEP_CONST, r7, 4
    m_dout_update
; Timed window: t0; EN normal (29 drives high); poll 31 high; t1.
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &r13, ICSS_IEP_CONST, r8, 4
    m_wait_din_hi EDIO_D_IN
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    qbne    s_back_to, r25, 0
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    qba     s_back_done
s_back_to:
    add     r21, r21, 1
s_back_done:
    sub     r6, r6, 1
    qbne    s_back_loop, r6, 0
    m_store_rec

; COST_SBCO_DATA_OUT (11): one sbco to DATA_OUT per sample, no wire.
; Timed: t0; sbco r0 -> DATA_OUT; t1. Value 0 keeps pins in current state.
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
cs_loop:
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sbco    &r0, ICSS_IEP_CONST, r7, 4
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    sub     r6, r6, 1
    qbne    cs_loop, r6, 0
    m_store_rec

; COST_LBCO_DATA_IN_RAW (12): one lbco from DATA_IN_RAW per sample.
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
cl_loop:
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    lbco    &r23, ICSS_IEP_CONST, r9, 4
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    sub     r6, r6, 1
    qbne    cl_loop, r6, 0
    m_store_rec

; EDIO_POLL_PERIOD (13): one poll body (lbco + never-taken branch).
; qbbs on r0 bit 0 is never taken. [ASSUMPTION] this approximates one loop.
    m_rearm
    m_init_rec
    ldi     r6, BENCH_SAMPLES
ep_loop:
    lbco    &r2, ICSS_PRU_CTRL_CONST, 0x0C, 4
    lbco    &r23, ICSS_IEP_CONST, r9, 4
    qbbs    ep_next, r0, 0
ep_next:
    lbco    &r3, ICSS_PRU_CTRL_CONST, 0x0C, 4
    sub     r4, r3, r2
    sub     r4, r4, r22
    m_acc
    sub     r6, r6, 1
    qbne    ep_loop, r6, 0
    m_store_rec

; Header: done = 1.
    ldi     r2, 1
    sbco    &r2, ICSS_DMEM0_CONST, 16, 4
    halt
    .endif

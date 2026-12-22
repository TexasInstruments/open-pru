; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
;***************************************************************************
;   File:     main.asm  (ICSSG0 PRU0, LP-AM243)
;
;   Brief:    Driver for the Waveshare 7.3inch e-Paper HAT (E), 800 x 480,
;             six colours, 4 bits per pixel. Waits for EPD_CMD_SHOW in the
;             mailbox (epd_shared.inc), then does everything the panel
;             needs: power up, reset, start-up registers, image data from
;             memory, refresh, power off, deep sleep, supply off.
;
;   The command sequence and its values are those of Waveshare's
;   EPD_7in3e.c (github.com/waveshareteam/e-Paper).
;
;   Pins (BP = BoosterPack pin number on LP-AM243 Rev A):
;     DC    r30.t3   PRG0_PRU0_GPO3   BP.19   low = command, high = data
;     RST   r30.t5   PRG0_PRU0_GPO5   BP.13   low = reset AND supply off
;     DIN   r30.t13  PRG0_PRU0_GPO13  BP.15
;     CLK   r30.t16  PRG0_PRU0_GPO16  BP.7    SPI mode 0, idle low
;     CS    r30.t17  PRG0_PRU0_GPO17  BP.18   active low, per byte
;     BUSY  r31.t15  PRG0_PRU0_GPI15  BP.12   low = busy
;
;   RST also drives the load switch on the HAT, so RST low means the panel
;   has no supply. While it is off, every output stays low so that nothing
;   feeds the unpowered level shifter.
;
; ---- Register map ---------------------------------------------------------
; Reg      Use                                   Live in          Owner
; r0       scratch                               everywhere       -
; r3.w2    return address, SPI byte functions    call             FN_SEND_*
; r4.w0    return address                        call             FN_WAIT_IDLE
; r4.w2    return address                        call             FN_DELAY_MS
; r10      result: BUSY time in ms               call             FN_WAIT_IDLE
; r11      1 ms loop counter                     call             FN_DELAY_MS
; r12      argument: number of ms                call             FN_DELAY_MS
; r13      argument: time-out in ms              call             FN_WAIT_IDLE
; r14.b0   argument: byte to send                call             FN_SEND_*
; r15      byte being shifted, MSB in t31        call             FN_SEND_*
; r16.b0   bit counter    r16.b1  pad counter    call             FN_SEND_*
; r17      frame read address                    data phase       main
; r18      frame bytes left                      data phase       main
; r19      number of commands finished           always           main
; r20.b0   consecutive idle samples              call             FN_WAIT_IDLE
; r21      refresh error, reported at the end    show             main
; No C code is linked, so r2/r3 are not reserved.
;
; ---- Cycle budget (200 MHz, 5 ns per cycle; panel datasheet 7-3-2) --------
; Path                          Budget       Simulated (clpru build)
; clock period                  >= 50 ns     195 ns (5.1 MHz)
; clock high / low              >= 25 ns     100 / 95 ns
; DIN setup to clock rise       >= 30 ns     80 ns
; DIN hold after clock rise     >= 30 ns     115 ns
; CS low to first clock rise    >= 60 ns     90 ns
; last clock rise to CS high    >= 65 ns     175 ns
; CS high between bytes         >= 40 ns     90 ns
; whole frame, 192000 bytes     none         0.35 s, measured on LP-AM243
;***************************************************************************

    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main
    .sect       ".text"

    .include "epd_shared.inc"

DC_BIT      .set 3
RST_BIT     .set 5
DIN_BIT     .set 13
CLK_BIT     .set 16
CS_BIT      .set 17
BUSY_BIT    .set 15                     ; in r31

CTPPR0_OFS  .set 0x28                   ; PRU_CTRL CONSTANT_TABLE_PROG_PTR_0
C28_BLK     .set 0x0100                 ; C28 = 0x0100 << 8 = 0x10000

; The simulator tests build with smaller values (--asm_define) because
; 1 ms is 200000 simulated instructions.
    .if !$isdefed("MS_LOOPS")
MS_LOOPS    .set 100000                 ; 2 cycles each: 1 ms at 200 MHz
    .endif
    .if !$isdefed("SPI_PAD")
SPI_PAD     .set 6                      ; see m_pad: 100 ns half periods
    .endif

BUSY_TMO_MS     .set 5000               ; reset, power on, power off
REFRESH_TMO_MS  .set 60000              ; refresh is about 25 s, more if cold
REFRESH_MIN_MS  .set 1000               ; anything shorter did not refresh
IDLE_SAMPLES    .set 3                  ; BUSY high this often, 1 ms apart

; m_pad - wait. PEAK cycles: 1 + 2 * count. count: 1..255. Modifies r16.b1
m_pad   .macro  count
        ldi     r16.b1, count           ; 1
PAD?:   sub     r16.b1, r16.b1, 1       ; 1
        qbne    PAD?, r16.b1, 0         ; 1
        .endm

; m_cmd / m_dat - send one command or data byte. PEAK cycles: 2 +
; FN_SEND_*. Modifies r3.w2, r14, r15, r16
m_cmd   .macro  value
        ldi     r14.b0, value
        jal     r3.w2, FN_SEND_CMD
        .endm
m_dat   .macro  value
        ldi     r14.b0, value
        jal     r3.w2, FN_SEND_DATA
        .endm

; m_phase - publish progress. PEAK cycles: 2 + the store to shared RAM.
; value: EPD_PH_*. Modifies r0
m_phase .macro  value
        ldi     r0, value
        sbco    &r0, c28, EPD_PHASE, 4
        .endm

; m_delay_ms - wait. PEAK cycles: 2 + FN_DELAY_MS. count: 1..65535.
; Modifies r4.w2, r11, r12
m_delay_ms .macro count
        ldi     r12, count
        jal     r4.w2, FN_DELAY_MS
        .endm

main:
        ldi     r30, 0                  ; all low: panel supply off
        zero    &r0, 120                ; r0..r29
        ldi     r0, C28_BLK
        sbco    &r0.w0, c11, CTPPR0_OFS, 2 ; C28 -> shared RAM
        zero    &r0, 4
        sbco    &r0, c28, EPD_CMD, 4
        sbco    &r0, c28, EPD_PHASE, 4
        sbco    &r0, c28, EPD_ERROR, 4
        sbco    &r0, c28, EPD_DONE_COUNT, 4
        ldi32   r0, EPD_MAGIC_VALUE
        sbco    &r0, c28, EPD_MAGIC, 4  ; ready

WAIT_CMD:
        lbco    &r0, c28, EPD_CMD, 4
        qbeq    WAIT_CMD, r0, EPD_CMD_NONE
        zero    &r21, 4
        sbco    &r21, c28, EPD_ERROR, 4
        qbne    ARG_ERROR, r0, EPD_CMD_SHOW
        lbco    &r17, c28, EPD_FRAME_ADDR, 8 ; r17 address, r18 length
        qbeq    ARG_ERROR, r18, 0

; ---- supply on, reset ----------------------------------------------------
        m_phase EPD_PH_RESET
        set     r30, r30, RST_BIT       ; supply on
        m_delay_ms 1                    ; level shifter up before CS goes high
        set     r30, r30, CS_BIT
        m_delay_ms 20
        clr     r30, r30, RST_BIT
        m_delay_ms 2
        set     r30, r30, RST_BIT
        m_delay_ms 20
        ldi     r13, BUSY_TMO_MS
        jal     r4.w0, FN_WAIT_IDLE
        sbco    &r10, c28, EPD_MS_RESET, 4
        m_delay_ms 30

; ---- start-up registers (EPD_7IN3E_Init) ---------------------------------
        m_phase EPD_PH_INIT
        m_cmd   0xAA
        m_dat   0x49
        m_dat   0x55
        m_dat   0x20
        m_dat   0x08
        m_dat   0x09
        m_dat   0x18
        m_cmd   0x01
        m_dat   0x3F
        m_cmd   0x00
        m_dat   0x5F
        m_dat   0x69
        m_cmd   0x03
        m_dat   0x00
        m_dat   0x54
        m_dat   0x00
        m_dat   0x44
        m_cmd   0x05
        m_dat   0x40
        m_dat   0x1F
        m_dat   0x1F
        m_dat   0x2C
        m_cmd   0x06
        m_dat   0x6F
        m_dat   0x1F
        m_dat   0x17
        m_dat   0x49
        m_cmd   0x08
        m_dat   0x6F
        m_dat   0x1F
        m_dat   0x1F
        m_dat   0x22
        m_cmd   0x30
        m_dat   0x03
        m_cmd   0x50
        m_dat   0x3F
        m_cmd   0x60
        m_dat   0x02
        m_dat   0x00
        m_cmd   0x61                    ; resolution 800 x 480
        m_dat   0x03
        m_dat   0x20
        m_dat   0x01
        m_dat   0xE0
        m_cmd   0x84
        m_dat   0x01
        m_cmd   0xE3
        m_dat   0x2F
        m_cmd   0x04                    ; power on
        ldi     r13, BUSY_TMO_MS
        jal     r4.w0, FN_WAIT_IDLE

; ---- image data ----------------------------------------------------------
        m_phase EPD_PH_DATA
        m_cmd   0x10
DATA_LOOP:
        lbbo    &r14.b0, r17, 0, 1
        jal     r3.w2, FN_SEND_DATA
        add     r17, r17, 1
        sub     r18, r18, 1
        qbne    DATA_LOOP, r18, 0

; ---- refresh (EPD_7IN3E_TurnOnDisplay) -----------------------------------
        m_phase EPD_PH_POWER_ON
        m_cmd   0x04
        ldi     r13, BUSY_TMO_MS
        jal     r4.w0, FN_WAIT_IDLE
        sbco    &r10, c28, EPD_MS_PWR_ON, 4
        m_cmd   0x06
        m_dat   0x6F
        m_dat   0x1F
        m_dat   0x17
        m_dat   0x49

        m_phase EPD_PH_REFRESH
        m_cmd   0x12
        m_dat   0x00
        ldi     r13, REFRESH_TMO_MS
        jal     r4.w0, FN_WAIT_IDLE
        sbco    &r10, c28, EPD_MS_REFRESH, 4
        ldi     r0, REFRESH_MIN_MS
        qbge    REFRESH_OK, r0, r10     ; r10 >= minimum
        ldi     r21, EPD_ERR_SHORT      ; report it after a clean power off
REFRESH_OK:

        m_phase EPD_PH_POWER_OFF
        m_cmd   0x02
        m_dat   0x00
        ldi     r13, BUSY_TMO_MS
        jal     r4.w0, FN_WAIT_IDLE
        sbco    &r10, c28, EPD_MS_PWR_OFF, 4

        m_phase EPD_PH_SLEEP
        m_cmd   0x07                    ; deep sleep
        m_dat   0xA5
        m_delay_ms 2000                 ; as Waveshare's epd7in3e.py
        ldi     r30, 0                  ; supply off
        m_phase EPD_PH_OFF
        jmp     FINISH

ARG_ERROR:
        ldi     r21, EPD_ERR_ARG
        jmp     FINISH

BUSY_ERROR:                             ; from FN_WAIT_IDLE, phase is kept
        ldi     r30, 0                  ; supply off
        ldi     r21, EPD_ERR_BUSY

FINISH:                                 ; r21 = error code
        sbco    &r21, c28, EPD_ERROR, 4
        ldi     r0, EPD_CMD_NONE
        sbco    &r0, c28, EPD_CMD, 4
        add     r19, r19, 1
        sbco    &r19, c28, EPD_DONE_COUNT, 4 ; last: the host waits for this
        jmp     WAIT_CMD

        halt                            ; not reached

;***************************************************************************
; FN_SEND_CMD / FN_SEND_DATA - send r14.b0, MSB first, SPI mode 0
;   Pseudo code: DC = command ? 0 : 1; CS = 0
;                for 8 bits: DIN = bit; wait; CLK = 1; wait; CLK = 0
;                wait; CS = 1; wait
;   PEAK cycles: about 370 (SPI_PAD = 6)
;   Parameters:  r14.b0 byte; return address in r3.w2
;   Modifies:    r15, r16, r30
;***************************************************************************
FN_SEND_CMD:
        clr     r30, r30, DC_BIT
        qba     SEND_BYTE
FN_SEND_DATA:
        set     r30, r30, DC_BIT
SEND_BYTE:
        lsl     r15, r14.b0, 24
        ldi     r16.b0, 8
        clr     r30, r30, CS_BIT
BIT_LOOP:                               ; clock is low
        qbbs    BIT_ONE, r15, 31        ; 1
        clr     r30, r30, DIN_BIT       ; 1
        qba     BIT_OUT                 ; 1
BIT_ONE:
        set     r30, r30, DIN_BIT       ; 1
        qba     BIT_OUT                 ; 1  keeps both paths equal
BIT_OUT:
        lsl     r15, r15, 1             ; 1
        m_pad   SPI_PAD                 ; 1 + 2 * SPI_PAD
        set     r30, r30, CLK_BIT       ; 1  panel samples DIN here
        m_pad   SPI_PAD
        m_pad   2                       ; 5
        sub     r16.b0, r16.b0, 1       ; 1
        clr     r30, r30, CLK_BIT       ; 1
        qbne    BIT_LOOP, r16.b0, 0     ; 1
        m_pad   SPI_PAD
        set     r30, r30, CS_BIT
        m_pad   5                       ; CS high time before the next byte
        jmp     r3.w2

;***************************************************************************
; FN_DELAY_MS - wait r12 milliseconds
;   Pseudo code: repeat r12 times: spin MS_LOOPS * 2 cycles
;   PEAK cycles: r12 * (2 * MS_LOOPS + 4)
;   Parameters:  r12 1..65535; return address in r4.w2
;   Modifies:    r11, r12
;***************************************************************************
FN_DELAY_MS:
        ldi32   r11, MS_LOOPS
DELAY_SPIN:
        sub     r11, r11, 1             ; 1
        qbne    DELAY_SPIN, r11, 0      ; 1
        sub     r12, r12, 1
        qbne    FN_DELAY_MS, r12, 0
        jmp     r4.w2

;***************************************************************************
; FN_WAIT_IDLE - wait until the panel releases BUSY (high)
;   Pseudo code: wait 10 ms, so that BUSY has gone low after a command
;                every 1 ms: BUSY high IDLE_SAMPLES times in a row -> done
;                r13 ms passed -> BUSY_ERROR
;   Parameters:  r13 time-out in ms; return address in r4.w0
;   Returns:     r10 = time until idle in ms, including the 10 ms
;   Modifies:    r4.w2, r10, r11, r12, r20.b0
;***************************************************************************
FN_WAIT_IDLE:
        m_delay_ms 10
        ldi     r10, 10
        ldi     r20.b0, 0
IDLE_LOOP:
        qbbc    IDLE_LOW, r31, BUSY_BIT
        add     r20.b0, r20.b0, 1
        qbeq    IDLE_DONE, r20.b0, IDLE_SAMPLES
        qba     IDLE_NEXT
IDLE_LOW:
        ldi     r20.b0, 0
IDLE_NEXT:
        m_delay_ms 1
        add     r10, r10, 1
        qblt    IDLE_LOOP, r13, r10     ; r10 < r13: keep waiting
        jmp     BUSY_ERROR
IDLE_DONE:
        jmp     r4.w0

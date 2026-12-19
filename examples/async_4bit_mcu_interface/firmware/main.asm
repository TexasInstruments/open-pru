; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/

;***************************************************************************************
;   File:     main.asm
;
;   Brief:    PRU0 as host of an asynchronous 4-bit strobe/DIR/WAIT bus to an MCU,
;             FPGA or ASIC peripheral. The R5F queues transfer descriptors in a
;             ring in PRU-ICSS Shared RAM; the PRU runs each one as a burst of
;             nibbles on the bus and writes a per-descriptor completion status.
;
;   Bus (PRU is the bus host):
;     STROBE  out  one nibble per STROBE period: 10 cycles low + 10 cycles high
;                  (50 ns + 50 ns at 200 MHz, 100 ns per nibble, 5 MB/s)
;     DIR     out  1 = write (PRU -> device), 0 = read (device -> PRU).
;                  Also the direction pin of an optional external transceiver.
;     WAIT_N  in   0 = the device stretches the current STROBE high phase
;     D[3:0]  i/o  data, low nibble of each byte first
;
;     Write: the PRU presents the nibble when STROBE falls (the whole low phase);
;            the device samples it on the STROBE rising edge.
;     Read:  the device drives the nibble after the STROBE rising edge; the PRU
;            samples it RD_SAMPLE_CYC cycles after the rising edge (default 9,
;            the last cycle of the high phase).
;     WAIT_N is polled in the cycle before the end of each high phase (write)
;            or the cycle before the read sample (read). See README.md for the
;            latest time after STROBE rises that a device may assert it.
;            If WAIT_N stays low for WAIT_TIMEOUT_US, the PRU ends the burst
;            (STROBE low, DIR = read, D pads HiZ) and completes the descriptor
;            with ST_ERR_WAIT.
;     STROBE idles low between bursts.
;
;   Build options (clpru -D / --asm_define, or the defaults below):
;     EXT_XCVR       0: D[3:0] are shared PRU GPO/GPI pads; the firmware tri-states
;                       them through IEP DIGIO_DATA_OUT_EN (default)
;                    1: an external transceiver steered by DIR; no DIGIO writes
;     CLK_MHZ        PRU core clock (200). Used only to turn the ns values below
;                    into cycles; the STROBE phases are always 10 cycles.
;     T_OE_NS        DIGIO_DATA_OUT_EN write (or DIR edge, EXT_XCVR = 1) to the
;                    pads changing state (20)
;     T_OFF_NS       DIR -> write to the device releasing D (20)
;     T_SU_NS        device setup time before the STROBE rise (10)
;     TA_MARGIN_NS   margin added to every turnaround gap (5)
;     RD_SAMPLE_CYC  read sample cycle in the high phase, 2..9 (9)
;     MAX_LEN        largest descriptor length in bytes, 1..POOL_SIZE (4096)
;     HOST_IRQ       1: signal the host on every completion (0)
;     HOST_IRQ_EVT   R31 event number 0..15 used when HOST_IRQ = 1 (2)
;     WAIT_TIMEOUT_US  longest WAIT_N stretch of one phase, in us, before the
;                    burst is aborted (100). 0 = wait forever.
;
;   Pin map: the single place for bit numbers is the "Pin map" block below.
;     D[3:0] must be R30/R31 bits 3..0; STROBE and DIR must be in R30 bits 4..7,
;     because one MOV to R30.b0 changes STROBE, DIR and D together.
;
;   Shared RAM ABI: see ../include/async4_if_abi.h (the values below must match).
;
;   Registers:
;     r0, r1   scratch, delay and WAIT_N timeout counter (r1)
;     r10      tail (ring index the PRU serves next)
;     r11      head (ring index the host writes next)
;     r12      C28 offset of the current descriptor
;     r14      bytes left in the burst
;     r15      PRU local address of the next pool byte
;     r16, r17 burst data
;     r18-r20  descriptor words 0..2 (cmd/len, buf_offset, seq)
;     r21      current bus direction (DIR_READ / DIR_WRITE)
;     r22      completion code
;     r24      address of IEP DIGIO_DATA_OUT_EN
;     r25, r26 DATA_OUT_EN values: D pads HiZ / D pads driven
;     r27      MAX_LEN
;     r28      POOL_SIZE
;     r29      PRU local address of the pool
;
;***************************************************************************************

; CCS/makefile specific settings
    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main
    .sect       ".text"

;---------------------------------------------------------------------------------------
; Build options (defaults)
;---------------------------------------------------------------------------------------
    .if !$isdefed("EXT_XCVR")
EXT_XCVR        .set 0
    .endif
    .if !$isdefed("CLK_MHZ")
CLK_MHZ         .set 200
    .endif
    .if !$isdefed("T_OE_NS")
T_OE_NS         .set 20
    .endif
    .if !$isdefed("T_OFF_NS")
T_OFF_NS        .set 20
    .endif
    .if !$isdefed("T_SU_NS")
T_SU_NS         .set 10
    .endif
    .if !$isdefed("TA_MARGIN_NS")
TA_MARGIN_NS    .set 5
    .endif
    .if !$isdefed("RD_SAMPLE_CYC")
RD_SAMPLE_CYC   .set 9
    .endif
    .if !$isdefed("MAX_LEN")
MAX_LEN         .set 4096
    .endif
    .if !$isdefed("HOST_IRQ")
HOST_IRQ        .set 0
    .endif
    .if !$isdefed("HOST_IRQ_EVT")
HOST_IRQ_EVT    .set 2
    .endif
    .if !$isdefed("WAIT_TIMEOUT_US")
WAIT_TIMEOUT_US .set 100
    .endif

;---------------------------------------------------------------------------------------
; Pin map (R30 = GPO, R31 = GPI of PRU0)
;---------------------------------------------------------------------------------------
D_MASK          .set 0x0F           ; D[3:0] on bits 3..0 (R30 out, R31 in)
STB_BIT         .set 4              ; STROBE, R30
DIR_BIT         .set 5              ; DIR, R30
WAITN_BIT       .set 4              ; WAIT_N, R31
DIRW_B0         .set (1 << DIR_BIT) ; R30.b0 bits that go with a write nibble

;---------------------------------------------------------------------------------------
; Shared RAM ABI (must match ../include/async4_if_abi.h)
;---------------------------------------------------------------------------------------
SHM_LOCAL       .set 0x00010000     ; PRU-ICSS Shared RAM, PRU local address
SHM_SIZE        .set 0x8000         ; AM261x ICSSM Shared RAM: 32 KB
OFF_HEAD        .set 0x00           ; u32 written by the host
OFF_TAIL        .set 0x04           ; u32 written by the PRU
OFF_FW_ID       .set 0x08           ; u32 written by the PRU once it runs
OFF_RING        .set 0x10           ; descriptor ring
RING_SIZE       .set 16
RING_MASK       .set 15
DESC_SHIFT      .set 4              ; 16-byte descriptors
DESC_STATUS     .set 12             ; offset of the status word in a descriptor
STATUS_SEQ_SHIFT .set 16            ; status = (seq << STATUS_SEQ_SHIFT) | code
POOL_OFF        .set 0x0200         ; data pool
POOL_SIZE       .set 0x4000
POOL_LOCAL      .set SHM_LOCAL + POOL_OFF   ; PRU local address of the pool
FW_ID           .set 0x34A50001     ; "4-bit async interface", ABI version 1
CMD_WRITE       .set 0
CMD_READ        .set 1
ST_OK           .set 0x01
ST_ERR_LEN      .set 0x81           ; len == 0 or len > MAX_LEN
ST_ERR_RANGE    .set 0x82           ; buf_offset + len > POOL_SIZE
ST_ERR_CMD      .set 0x83           ; unknown command
ST_ERR_WAIT     .set 0x84           ; WAIT_N held low for WAIT_TIMEOUT_US

;---------------------------------------------------------------------------------------
; Registers
;---------------------------------------------------------------------------------------
PRU0_CTRL_BASE  .set 0x00022000
CTPPR0_OFF      .set 0x28
CTPPR0_VAL      .set 0x00000100     ; c28_pointer = 0x0100 -> C28 = 0x0001_0000
IEP_DIGIO_OUT_EN .set 0x0002E314    ; IEP DIGIO_DATA_OUT_EN: 1 = HiZ, 0 = drive
D_OE_HIZ        .set D_MASK         ; D pads HiZ, all other bits driven
D_OE_DRIVE      .set 0
DIR_READ        .set 0
DIR_WRITE       .set 1
R31_IRQ_VAL     .set (1 << 5) | HOST_IRQ_EVT

;---------------------------------------------------------------------------------------
; Turnaround gaps, in cycles, rounded up: CYC(x) = ceil(x * CLK_MHZ / 1000)
;   OE_CYC   DATA_OUT_EN = HiZ (EXT_XCVR 0) or DIR -> read (EXT_XCVR 1) to the
;            first read STROBE rise: our pads are off before the device may drive.
;   OFF_CYC  DIR -> write to DATA_OUT_EN = drive: the device has released D.
;   DRV_CYC  DATA_OUT_EN = drive (EXT_XCVR 0) or DIR -> write (EXT_XCVR 1) to the
;            first write STROBE rise: the first nibble is on D T_SU_NS before it.
;---------------------------------------------------------------------------------------
OE_CYC          .set ((T_OE_NS + TA_MARGIN_NS) * CLK_MHZ + 999) / 1000
OFF_CYC         .set ((T_OFF_NS + TA_MARGIN_NS) * CLK_MHZ + 999) / 1000
DRV_CYC         .set ((T_OE_NS + T_SU_NS + TA_MARGIN_NS) * CLK_MHZ + 999) / 1000

; Delays padded in the code paths below (fixed instruction cycles subtracted)
WR_REL_PAD      .set OFF_CYC - 1    ; after MOV (DIR -> write), before SBBO drive
WR_DRV_PAD      .set DRV_CYC - 3    ; after SBBO (2 cycles), before QBA (1)
RD_HIZ_PAD      .set OE_CYC - 3     ; after SBBO (2 cycles), before QBA (1)
XW_PAD          .set DRV_CYC - 2    ; after MOV (DIR -> write), before QBA (1)
XR_PAD          .set OE_CYC - 2     ; after CLR (DIR -> read), before QBA (1)
RS_PRE          .set RD_SAMPLE_CYC - 2  ; high phase: cycles before the WAIT_N poll
RS_POST         .set 9 - RD_SAMPLE_CYC  ; high phase: cycles after the sample
; WAIT_N timeout: the out-of-line wait loop takes 3 cycles per pass
WAIT_TO_LOOPS   .set (WAIT_TIMEOUT_US * CLK_MHZ + 2) / 3
; main clears r0..r29 (r30 and r31 are the GPO and GPI)
ZERO_BYTES      .set 30 * 4

    .if (RD_SAMPLE_CYC < 2) | (RD_SAMPLE_CYC > 9)
    .emsg "RD_SAMPLE_CYC must be 2..9"
    .endif
    .if (WR_REL_PAD < 0) | (WR_DRV_PAD < 0) | (RD_HIZ_PAD < 0) | (XW_PAD < 0) | (XR_PAD < 0)
    .emsg "turnaround gaps too short for the fixed code path: raise TA_MARGIN_NS"
    .endif
    .if (MAX_LEN < 1) | (MAX_LEN > POOL_SIZE)
    .emsg "MAX_LEN must be 1..POOL_SIZE"
    .endif
    .if (OFF_RING + (RING_SIZE << DESC_SHIFT)) > POOL_OFF
    .emsg "the descriptor ring overlaps the pool: raise POOL_OFF"
    .endif
    ; + 1: the write burst reads one byte past the end of its buffer
    .if (POOL_OFF + POOL_SIZE + 1) > SHM_SIZE
    .emsg "the pool (plus one read-ahead byte) must fit in Shared RAM"
    .endif
    .if (WAIT_TIMEOUT_US < 0) | (WAIT_TIMEOUT_US > 1000000)
    .emsg "WAIT_TIMEOUT_US must be 0..1000000"
    .endif

; Exact delays. Each block below burns exactly N cycles (N >= 0) for one of the
; pad values above: one NOP if N is even and > 0, then either one NOP (rest = 1)
; or LDI + a 2-cycle loop (rest = 3, 5, ...). Written out inline (not as a macro)
; so that every .if is evaluated at the place of use.
WR_REL_PAD_E    .set 1 - (WR_REL_PAD % 2)
WR_REL_PAD_R    .set WR_REL_PAD - WR_REL_PAD_E
WR_DRV_PAD_E    .set 1 - (WR_DRV_PAD % 2)
WR_DRV_PAD_R    .set WR_DRV_PAD - WR_DRV_PAD_E
RD_HIZ_PAD_E    .set 1 - (RD_HIZ_PAD % 2)
RD_HIZ_PAD_R    .set RD_HIZ_PAD - RD_HIZ_PAD_E
XW_PAD_E        .set 1 - (XW_PAD % 2)
XW_PAD_R        .set XW_PAD - XW_PAD_E
XR_PAD_E        .set 1 - (XR_PAD % 2)
XR_PAD_R        .set XR_PAD - XR_PAD_E
RS_PRE_E        .set 1 - (RS_PRE % 2)
RS_PRE_R        .set RS_PRE - RS_PRE_E
RS_POST_E       .set 1 - (RS_POST % 2)
RS_POST_R       .set RS_POST - RS_POST_E

;***************************************************************************************
; main: initialisation
;
;   The host must initialise the ring (head = tail = 0, statuses cleared) before it
;   starts this PRU. The PRU resumes at the tail value it finds and never resets it.
;
;   main is the linker entry point (--entry_point=main in the makefile and the
;   projectspec, as in the other OpenPRU examples), so it keeps that name rather
;   than an FN_ prefix. The labels after it are local branch targets of the same
;   routine, which never returns.
;
;   Modifies: r0-r29 (cleared), r30; sets r10, r21, r24-r29 for the routines below
;***************************************************************************************
    .asmfunc
main:
    zero    &r0, ZERO_BYTES                 ; r0..r29

    ; C28 -> Shared RAM before any C28 access (CTPPR0.c28_pointer resets to 0,
    ; which would point C28 at this PRU's own Data RAM).
    ldi32   r1, PRU0_CTRL_BASE
    ldi32   r0, CTPPR0_VAL
    sbbo    &r0, r1, CTPPR0_OFF, 4

    ; Bus idle: STROBE low, DIR = read, D pads HiZ (EXT_XCVR = 0)
    ldi     r30, 0
    ldi     r21, DIR_READ
    ldi32   r24, IEP_DIGIO_OUT_EN
    ldi     r25, D_OE_HIZ
    ldi     r26, D_OE_DRIVE
    .if EXT_XCVR == 0
    sbbo    &r25, r24, 0, 4
    .endif

    ldi     r27, MAX_LEN
    ldi32   r28, POOL_SIZE
    ldi32   r29, POOL_LOCAL
    lbco    &r10, c28, OFF_TAIL, 4
    ldi32   r0, FW_ID
    sbco    &r0, c28, OFF_FW_ID, 4

;***************************************************************************************
; Dispatcher: wait for head != tail, validate the descriptor, run the burst,
; write the status word, then advance tail.
;
;   Descriptor (16 bytes): u8 cmd, u8 rsvd, u16 len | u16 buf_offset, u16 rsvd |
;                          u16 seq, u16 rsvd | u32 status
;   status = (seq << 16) | code, written by the PRU before it advances tail.
;   A descriptor that fails validation completes with an error code and does not
;   touch the bus.
;
;   Modifies: r0, r11, r12, r14, r15, r18-r20, r22
;
;   INTENTIONALLY_UNBOUNDED_LOOP: poll waits for the host as long as the ring is
;   empty; this is the PRU's idle state.
;***************************************************************************************
poll:
    lbco    &r11, c28, OFF_HEAD, 4
    qbeq    poll, r11, r10
    lsl     r12, r10, DESC_SHIFT
    add     r12, r12, OFF_RING
    lbco    &r18, c28, r12, 12

    ; len: 1..MAX_LEN
    ldi     r22, ST_ERR_LEN
    mov     r14, r18.w2
    qbeq    complete, r14, 0
    qblt    complete, r14, r27              ; MAX_LEN < len
    ; buf_offset + len <= POOL_SIZE
    ldi     r22, ST_ERR_RANGE
    mov     r15, r19.w0
    add     r0, r15, r14
    qblt    complete, r0, r28               ; POOL_SIZE < buf_offset + len
    ; cmd: CMD_WRITE or CMD_READ
    ldi     r22, ST_ERR_CMD
    qblt    complete, r18.b0, CMD_READ      ; CMD_READ < cmd
    add     r15, r15, r29
    ldi     r22, ST_OK
    qbeq    do_read, r18.b0, CMD_READ

;***************************************************************************************
; Write burst (PRU -> device)
;
;   Cycle plan of one byte (c0 = the instruction that presents the low nibble):
;     c0  low nibble on D, STROBE low     c10 STROBE rise (device samples)
;     c19 WAIT_N poll                     c20 high nibble on D, STROBE low
;     c21-c29 load and split the next byte
;     c30 STROBE rise                     c31 last byte?
;     c39 WAIT_N poll                     c40 = next c0 (or the final STROBE fall)
;   Every phase is exactly 10 cycles, LBBO from Shared RAM counted as 3 cycles.
;   Spare cycles: 8 in the low-nibble low phase, 8 in each high phase (7 in the
;   second), 0 in the high-nibble low phase.
;   The load in c21 of the last byte reads one byte past the buffer; the value is
;   not used. For a buffer that ends at the end of the pool that byte is at
;   POOL_OFF + POOL_SIZE, which the build checks above keep inside Shared RAM.
;   A WAIT_N poll that sees WAIT_N low branches to an out-of-line wait loop (see
;   "WAIT_N wait loops"); the in-line path is the same 1 cycle either way.
;
;   Modifies: r1, r14-r17, r21, r30
;***************************************************************************************
do_write:
    lbbo    &r16.b0, r15, 0, 1
    add     r15, r15, 1
    and     r17.b0, r16.b0, D_MASK
    or      r17.b0, r17.b0, DIRW_B0
    lsr     r17.b1, r16.b0, 4
    or      r17.b1, r17.b1, DIRW_B0
    qbeq    w_go, r21, DIR_WRITE

    ; Read -> write turnaround
    ldi     r21, DIR_WRITE
    .if EXT_XCVR == 0
    mov     r30.b0, r17.b0                  ; t=0: DIR = write, first nibble preset, pads HiZ
    .if (WR_REL_PAD >= 1) * (WR_REL_PAD_E == 1)
    nop
    .endif
    .if WR_REL_PAD_R == 1
    nop
    .endif
    .if WR_REL_PAD_R >= 3
    ldi     r1, (WR_REL_PAD_R - 1) / 2
d_wrel:
    sub     r1, r1, 1
    qbne    d_wrel, r1, 0
    .endif
    sbbo    &r26, r24, 0, 4                 ; t=OFF_CYC: D pads drive (tri-state off)
    .if (WR_DRV_PAD >= 1) * (WR_DRV_PAD_E == 1)
    nop
    .endif
    .if WR_DRV_PAD_R == 1
    nop
    .endif
    .if WR_DRV_PAD_R >= 3
    ldi     r1, (WR_DRV_PAD_R - 1) / 2
d_wdrv:
    sub     r1, r1, 1
    qbne    d_wdrv, r1, 0
    .endif
    qba     w_rise0                         ; first rise DRV_CYC after the SBBO
    .endif
    .if EXT_XCVR == 1
    mov     r30.b0, r17.b0                  ; t=0: DIR = write (transceiver A -> B)
    .if (XW_PAD >= 1) * (XW_PAD_E == 1)
    nop
    .endif
    .if XW_PAD_R == 1
    nop
    .endif
    .if XW_PAD_R >= 3
    ldi     r1, (XW_PAD_R - 1) / 2
d_xw:
    sub     r1, r1, 1
    qbne    d_xw, r1, 0
    .endif
    qba     w_rise0                         ; first rise DRV_CYC after DIR
    .endif

w_go:
    mov     r30.b0, r17.b0                  ; c0  low nibble, STROBE low
    nop                                     ; c1  (the loop's QBA slot)
w_l0:
    nop                                     ; c2
    nop                                     ; c3
    nop                                     ; c4
    nop                                     ; c5
    nop                                     ; c6
    nop                                     ; c7
    nop                                     ; c8
    nop                                     ; c9
w_rise0:
    set     r30, r30, STB_BIT               ; c10 STROBE rise
    nop                                     ; c11
    nop                                     ; c12
    nop                                     ; c13
    nop                                     ; c14
    nop                                     ; c15
    nop                                     ; c16
    nop                                     ; c17
    nop                                     ; c18
w_poll0:
    qbbc    w_wait0, r31, WAITN_BIT         ; c19 stretch while WAIT_N = 0
w_rel0:
    mov     r30.b0, r17.b1                  ; c20 high nibble, STROBE fall
    lbbo    &r16.b0, r15, 0, 1              ; c21-c23 next byte
    add     r15, r15, 1                     ; c24
    and     r17.b0, r16.b0, D_MASK          ; c25
    or      r17.b0, r17.b0, DIRW_B0         ; c26
    lsr     r17.b1, r16.b0, 4               ; c27
    or      r17.b1, r17.b1, DIRW_B0         ; c28
    sub     r14, r14, 1                     ; c29
    set     r30, r30, STB_BIT               ; c30 STROBE rise
    qbeq    w_last, r14, 0                  ; c31
    nop                                     ; c32
    nop                                     ; c33
    nop                                     ; c34
    nop                                     ; c35
    nop                                     ; c36
    nop                                     ; c37
    nop                                     ; c38
w_poll1:
    qbbc    w_wait1, r31, WAITN_BIT         ; c39
w_rel1:
    mov     r30.b0, r17.b0                  ; c40 next low nibble, STROBE fall
    qba     w_l0                            ; c41
w_last:
    nop                                     ; c32
    nop                                     ; c33
    nop                                     ; c34
    nop                                     ; c35
    nop                                     ; c36
    nop                                     ; c37
    nop                                     ; c38
w_poll2:
    qbbc    w_wait2, r31, WAITN_BIT         ; c39
w_rel2:
    clr     r30, r30, STB_BIT               ; c40 final STROBE fall
    qba     complete

;***************************************************************************************
; Read burst (device -> PRU)
;
;   Cycle plan of one byte (c10 = rise of the low nibble, S = RD_SAMPLE_CYC):
;     c2-c6  store the previous byte          c10    STROBE rise
;     c9+S   WAIT_N poll   c10+S  sample      c20    STROBE fall
;     c30    STROBE rise
;     c29+S  WAIT_N poll   c30+S  sample      c40    STROBE fall, c41 loop
;   Every phase is exactly 10 cycles. The first byte enters at r_rise0.
;   WAIT_N polls branch to the out-of-line wait loops as in the write burst.
;
;   Modifies: r1, r14-r17, r21, r30
;***************************************************************************************
do_read:
    qbeq    r_rise0, r21, DIR_READ

    ; Write -> read turnaround
    ldi     r21, DIR_READ
    .if EXT_XCVR == 0
    clr     r30, r30, DIR_BIT               ; DIR = read
    sbbo    &r25, r24, 0, 4                 ; t=0: D pads HiZ
    .if (RD_HIZ_PAD >= 1) * (RD_HIZ_PAD_E == 1)
    nop
    .endif
    .if RD_HIZ_PAD_R == 1
    nop
    .endif
    .if RD_HIZ_PAD_R >= 3
    ldi     r1, (RD_HIZ_PAD_R - 1) / 2
d_rhiz:
    sub     r1, r1, 1
    qbne    d_rhiz, r1, 0
    .endif
    qba     r_rise0                         ; first rise OE_CYC after the SBBO
    .endif
    .if EXT_XCVR == 1
    clr     r30, r30, DIR_BIT               ; t=0: DIR = read (transceiver B -> A)
    .if (XR_PAD >= 1) * (XR_PAD_E == 1)
    nop
    .endif
    .if XR_PAD_R == 1
    nop
    .endif
    .if XR_PAD_R >= 3
    ldi     r1, (XR_PAD_R - 1) / 2
d_xr:
    sub     r1, r1, 1
    qbne    d_xr, r1, 0
    .endif
    qba     r_rise0                         ; first rise OE_CYC after DIR
    .endif

r_l0:
    lsl     r17.b0, r17.b0, 4               ; c2  previous byte: high nibble
    or      r16.b1, r16.b0, r17.b0          ; c3
    sbbo    &r16.b1, r15, 0, 1              ; c4-c5
    add     r15, r15, 1                     ; c6
    nop                                     ; c7
    nop                                     ; c8
    nop                                     ; c9
r_rise0:
    set     r30, r30, STB_BIT               ; c10 STROBE rise
    .if (RS_PRE >= 1) * (RS_PRE_E == 1)
    nop
    .endif
    .if RS_PRE_R == 1
    nop
    .endif
    .if RS_PRE_R >= 3
    ldi     r1, (RS_PRE_R - 1) / 2
d_pre0:
    sub     r1, r1, 1
    qbne    d_pre0, r1, 0
    .endif
r_poll0:
    qbbc    r_wait0, r31, WAITN_BIT         ; c9+S
r_samp0:
    and     r16.b0, r31.b0, D_MASK          ; c10+S low nibble
    .if (RS_POST >= 1) * (RS_POST_E == 1)
    nop
    .endif
    .if RS_POST_R == 1
    nop
    .endif
    .if RS_POST_R >= 3
    ldi     r1, (RS_POST_R - 1) / 2
d_post0:
    sub     r1, r1, 1
    qbne    d_post0, r1, 0
    .endif
    clr     r30, r30, STB_BIT               ; c20 STROBE fall
    sub     r14, r14, 1                     ; c21
    nop                                     ; c22
    nop                                     ; c23
    nop                                     ; c24
    nop                                     ; c25
    nop                                     ; c26
    nop                                     ; c27
    nop                                     ; c28
    nop                                     ; c29
    set     r30, r30, STB_BIT               ; c30 STROBE rise
    .if (RS_PRE >= 1) * (RS_PRE_E == 1)
    nop
    .endif
    .if RS_PRE_R == 1
    nop
    .endif
    .if RS_PRE_R >= 3
    ldi     r1, (RS_PRE_R - 1) / 2
d_pre1:
    sub     r1, r1, 1
    qbne    d_pre1, r1, 0
    .endif
r_poll1:
    qbbc    r_wait1, r31, WAITN_BIT         ; c29+S
r_samp1:
    and     r17.b0, r31.b0, D_MASK          ; c30+S high nibble
    .if (RS_POST >= 1) * (RS_POST_E == 1)
    nop
    .endif
    .if RS_POST_R == 1
    nop
    .endif
    .if RS_POST_R >= 3
    ldi     r1, (RS_POST_R - 1) / 2
d_post1:
    sub     r1, r1, 1
    qbne    d_post1, r1, 0
    .endif
    clr     r30, r30, STB_BIT               ; c40 STROBE fall
    qbne    r_l0, r14, 0                    ; c41
    lsl     r17.b0, r17.b0, 4               ; store the last byte
    or      r16.b1, r16.b0, r17.b0
    sbbo    &r16.b1, r15, 0, 1

;***************************************************************************************
; complete: status word, then tail, then the optional host event
;
;   Modifies: r0, r1, r10, r31 (HOST_IRQ = 1)
;***************************************************************************************
complete:
    lsl     r0, r20, STATUS_SEQ_SHIFT       ; seq -> bits 31..16
    or      r0, r0, r22
    add     r1, r12, DESC_STATUS
    sbco    &r0, c28, r1, 4
    add     r10, r10, 1
    and     r10, r10, RING_MASK
    sbco    &r10, c28, OFF_TAIL, 4
    .if HOST_IRQ == 1
    ldi     r31, R31_IRQ_VAL
    .endif
    qba     poll

;***************************************************************************************
; WAIT_N wait loops (out of line, entered only while the device holds WAIT_N low)
;
;   One loop per poll site. Each pass is 3 cycles (QBBS, SUB, QBNE), so the PRU
;   sees WAIT_N go high within 3 cycles and branches back to the instruction after
;   its poll. After WAIT_TO_LOOPS passes (WAIT_TIMEOUT_US) it aborts the burst.
;   With WAIT_TIMEOUT_US = 0 each loop is a 2-cycle wait with no limit.
;
;   Modifies: r1
;***************************************************************************************
w_wait0:
    .if WAIT_TO_LOOPS > 0
    ldi32   r1, WAIT_TO_LOOPS
    .endif
w_wait0_l:
    qbbs    w_rel0, r31, WAITN_BIT
    .if WAIT_TO_LOOPS > 0
    sub     r1, r1, 1
    qbne    w_wait0_l, r1, 0
    qba     wait_abort
    .else
    qba     w_wait0_l                       ; INTENTIONALLY_UNBOUNDED_LOOP
    .endif

w_wait1:
    .if WAIT_TO_LOOPS > 0
    ldi32   r1, WAIT_TO_LOOPS
    .endif
w_wait1_l:
    qbbs    w_rel1, r31, WAITN_BIT
    .if WAIT_TO_LOOPS > 0
    sub     r1, r1, 1
    qbne    w_wait1_l, r1, 0
    qba     wait_abort
    .else
    qba     w_wait1_l                       ; INTENTIONALLY_UNBOUNDED_LOOP
    .endif

w_wait2:
    .if WAIT_TO_LOOPS > 0
    ldi32   r1, WAIT_TO_LOOPS
    .endif
w_wait2_l:
    qbbs    w_rel2, r31, WAITN_BIT
    .if WAIT_TO_LOOPS > 0
    sub     r1, r1, 1
    qbne    w_wait2_l, r1, 0
    qba     wait_abort
    .else
    qba     w_wait2_l                       ; INTENTIONALLY_UNBOUNDED_LOOP
    .endif

r_wait0:
    .if WAIT_TO_LOOPS > 0
    ldi32   r1, WAIT_TO_LOOPS
    .endif
r_wait0_l:
    qbbs    r_samp0, r31, WAITN_BIT
    .if WAIT_TO_LOOPS > 0
    sub     r1, r1, 1
    qbne    r_wait0_l, r1, 0
    qba     wait_abort
    .else
    qba     r_wait0_l                       ; INTENTIONALLY_UNBOUNDED_LOOP
    .endif

r_wait1:
    .if WAIT_TO_LOOPS > 0
    ldi32   r1, WAIT_TO_LOOPS
    .endif
r_wait1_l:
    qbbs    r_samp1, r31, WAITN_BIT
    .if WAIT_TO_LOOPS > 0
    sub     r1, r1, 1
    qbne    r_wait1_l, r1, 0
    qba     wait_abort
    .else
    qba     r_wait1_l                       ; INTENTIONALLY_UNBOUNDED_LOOP
    .endif

;***************************************************************************************
; wait_abort: WAIT_N stayed low for WAIT_TIMEOUT_US. End the burst with the bus in
; its idle state (STROBE low, DIR = read, D pads HiZ) and complete the descriptor
; with ST_ERR_WAIT. The device sees a STROBE fall while it still holds WAIT_N.
;
;   Modifies: r21, r22, r30; then continues in complete, which also modifies
;   r0, r1, r10 (the tail) and r31 (HOST_IRQ = 1)
;***************************************************************************************
wait_abort:
    ldi     r30, 0                          ; STROBE low, DIR = read
    ldi     r21, DIR_READ
    .if EXT_XCVR == 0
    sbbo    &r25, r24, 0, 4                 ; D pads HiZ
    .endif
    ldi     r22, ST_ERR_WAIT
    qba     complete
    .endasmfunc

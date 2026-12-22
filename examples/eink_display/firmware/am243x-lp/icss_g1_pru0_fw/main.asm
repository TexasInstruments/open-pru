; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
;
; ICSSG1 PRU0: sends the reply frame that the R5F built in the mailbox, on
; port 1 (RGMII2, J18). Sending as in eth_tx.asm of the electronica 2026
; pdm_audio_eth example: 64 bytes at a time through the TX_L2 FIFO, each when
; the FIFO is empty, then CRC and EOF. The hardware adds preamble and gap.
;
; ---- Register map ----------------------------------------------
; r0        scratch
; r2..r17   64 bytes of the frame
; r19       TX_L2 status (r19.b2 = fill level)
; r20       replies sent
; r28       NETM_TX (local address)
; c28       ICSSG1 shared RAM
; ---- Cycle budget ----------------------------------------------
; second half after the first   < 512 ns (64 bytes on the wire); the FIFO
; is polled every 2 cycles and the bytes are loaded before (hand count)

    .retain
    .retainrefs
    .global     main
    .sect       ".text"

    .include "net_shared.inc"

TXL2            .set 40                 ; XFR id of the TX_L2 FIFO
RX_RESET        .set 0xF4               ; r31.b2, as in the example
TX_FIFO_RESET   .set 0x40               ; r31.b3
TX_CRC_EOF      .set 0x2C00             ; r31.w2: append the CRC, end of frame
CTPPR0_PRU0     .set 0x22028            ; PRU0 CONSTANT_TABLE_PROG_PTR_0
C28_BLK         .set 0x0100             ; C28 = 0x10000

; m_send64 - queue r2..r17 when the FIFO is empty. PEAK cycles: 3 once it is
; empty; 64 bytes drain in 512 ns (171 cycles). Modifies r19
m_send64 .macro
WAIT?:  xin     TXL2, &r19, 4
        qbne    WAIT?, r19.b2, 0
        xout    TXL2, &r2, 64
        .endm

main:
        zero    &r0, 120                ; r0..r29
        ldi32   r1, CTPPR0_PRU0
        ldi     r0, C28_BLK
        sbbo    &r0.w0, r1, 0, 2
        ldi32   r28, 0x10000 + NETM_TX
        ldi     r31.b2, RX_RESET
        ldi     r31.b3, TX_FIFO_RESET
        nop
        nop
        sbco    &r20, c28, NETM_TX_GO, 4
        sbco    &r20, c28, NETM_TX_COUNT, 4
        ldi     r0, NET_MAGIC
        sbco    &r0, c28, NETM_TX_READY, 4

IDLE:
        lbco    &r0, c28, NETM_TX_GO, 4
        qbeq    IDLE, r0, 0
        lbbo    &r2, r28, 0, 64
        m_send64
        lbbo    &r2, r28, 64, 64
        m_send64
DRAINED:
        xin     TXL2, &r19, 4
        qbne    DRAINED, r19.b2, 0
        loop    PAD_END, 10
        nop
PAD_END:
        ldi     r31.w2, TX_CRC_EOF
        add     r20, r20, 1
        sbco    &r20, c28, NETM_TX_COUNT, 4
        zero    &r0, 4
        sbco    &r0, c28, NETM_TX_GO, 4 ; the R5F may build the next one
        qba     IDLE

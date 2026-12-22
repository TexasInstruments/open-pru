; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
;
; ICSSG1 PRU1: Gigabit Ethernet receiver on port 1 (RGMII2, J18) for the
; image upload. Receive loop taken from eth_rx.asm of the electronica 2026
; pdm_audio_eth example: RX_L2 banks A/B of 32 bytes, R18.b0 = write position
; in the 64-byte double buffer, RX_EOF on R31 bit 20.
;
; Per frame:
;   bank A  (bytes 0..31): own MAC or broadcast, IPv4 without options, UDP;
;           kept in DRAM1 for requests
;   bank B  (bytes 32..63): port, magic, version, type
;     chunk    of the open upload: bytes 64..1343 go to RX_ADDR + index x
;              1280 while they arrive, then GOT[index] = 1
;     request  bytes 0..63 go to NETM_REQ, then REQ_FULL = 1
;   the rest is drained until EOF.
; The image is protected by a CRC-32 that the R5F checks, not here.
;
; ---- Register map ----------------------------------------------
; r0, r1    scratch
; r2..r18   XIN target (r18.b0 write position); r10..r17 also bank A of a
;           request
; r19       MSRAM destination
; r20       chunk bytes left
; r21       chunk index
; r22..r27  counters FRAMES .. REQ_LOST
; r28       NETM_REQ (local address)
; r29       DRAM1 copy of bank A
; c28       ICSSG1 shared RAM
; ---- Cycle budget (333 MHz, 3 ns) ------------------------------
; Path                       Budget            Simulated (tests/test_net.py)
; one 32-byte bank           85 cyc (256 ns)   kept, chunks back to back
; EOF -> FIFO cleared        53 cyc (160 ns)   14 cyc

    .retain
    .retainrefs
    .global     main
    .sect       ".text"

    .include "net_shared.inc"

RXL2_A          .set 20                 ; XFR id of RX_L2 bank A
RXL2_B          .set 21
RX_EOF          .set 20                 ; r31 bit
RX_RESET        .set 0xF4               ; r31.b2: RX reset, clear EOF + error

IPV4_LE         .set 0x0008             ; bytes 12, 13 = 08 00
IP_VER_IHL      .set 0x45
IP_UDP          .set 17
PORT_LE         .set ((NET_PORT & 0xFF) << 8) | (NET_PORT >> 8)
UDP_CHUNK_LE    .set ((NET_UDP_CHUNK & 0xFF) << 8) | (NET_UDP_CHUNK >> 8)
UDP_REQUEST_LE  .set ((NET_UDP_REQUEST & 0xFF) << 8) | (NET_UDP_REQUEST >> 8)

CTPPR0_PRU1     .set 0x24028            ; PRU1 CONSTANT_TABLE_PROG_PTR_0
C28_BLK         .set 0x0100             ; C28 = 0x10000
SCRATCH         .set 0x2000             ; own data RAM

main:
        zero    &r0, 120                ; r0..r29
        ldi32   r1, CTPPR0_PRU1
        ldi     r0, C28_BLK
        sbbo    &r0.w0, r1, 0, 2
        ldi     r29, SCRATCH
        ldi32   r28, 0x10000 + NETM_REQ
        sbco    &r22, c28, NETM_FRAMES, 24
        ldi     r0, NET_MAGIC
        sbco    &r0, c28, NETM_RX_READY, 4
        or      r31.b2, r31.b2, RX_RESET

; ---- bank A ------------------------------------------------------
WAIT_A:
        xin     RXL2_A, &r2, 65
        qbbs    BAD, r31, RX_EOF        ; shorter than 32 bytes
        qbgt    WAIT_A, r18.b0, 33      ; until bytes 0..31 are there

        ldi     r0, IPV4_LE
        qbne    FOREIGN_A, r5.w0, r0.w0
        qbne    FOREIGN_A, r5.b2, IP_VER_IHL
        qbne    FOREIGN_A, r7.b3, IP_UDP
        ldi32   r0, NET_MAC_LO
        qbne    DST_BCAST, r2, r0
        ldi     r0, NET_MAC_HI
        qbeq    DST_OK, r3.w0, r0.w0
        qba     FOREIGN_A
DST_BCAST:
        fill    &r0, 4
        qbne    FOREIGN_A, r2, r0
        qbne    FOREIGN_A, r3.w0, r0.w0
DST_OK:
        sbbo    &r2, r29, 0, 32

; ---- bank B ------------------------------------------------------
WAIT_B:
        xin     RXL2_B, &r2, 65
        qbbs    B_EOF, r31, RX_EOF
        qblt    WAIT_B, r18.b0, 32      ; until the position has wrapped
        qba     B_READY
B_EOF:
        xin     RXL2_B, &r2, 65         ; the rest came with the EOF
B_READY:
        ldi     r0, PORT_LE
        qbne    FOREIGN_B, r3.w0, r0.w0
        ldi     r0, NET_MAGIC
        qbne    FOREIGN_B, r4.w2, r0.w0
        qbne    BAD_B, r5.b0, NET_VERSION
        qbeq    CHUNK, r5.b1, NET_T_CHUNK
        qbne    BAD_B, r5.b1, NET_T_REQUEST

; ---- request: hand it to the R5F ---------------------------------
        ldi     r0, UDP_REQUEST_LE
        qbne    BAD_B, r3.w2, r0.w0
        lbco    &r0, c28, NETM_REQ_FULL, 4
        qbne    REQ_LOST, r0, 0
        lbbo    &r10, r29, 0, 32        ; bank A
        sbbo    &r10, r28, 0, 32
        sbbo    &r2, r28, 32, 32
        ldi     r0, 1
        sbco    &r0, c28, NETM_REQ_FULL, 4
        qba     DRAIN_A
REQ_LOST:
        add     r27, r27, 1
        qba     DRAIN_A

; ---- chunk -------------------------------------------------------
CHUNK:
        ldi     r0, UDP_CHUNK_LE
        qbne    BAD_B, r3.w2, r0.w0
        mov     r21, r5.w2
        qble    BAD_B, r21, NET_CHUNKS  ; index 150 or more
        lbco    &r0, c28, NETM_RX_ADDR, 8 ; r0 buffer, r1 open upload id
        qbeq    STALE, r1, 0
        qbne    STALE, r1, r6
        lsl     r19, r21, 10            ; index x 1280
        lsl     r1, r21, 8
        add     r19, r19, r1
        add     r19, r19, r0
        ldi     r20, NET_CHUNK_BYTES
CK_A:
        xin     RXL2_A, &r2, 65
        qbbs    BAD, r31, RX_EOF        ; cut short, or bank A overwritten
        qbgt    CK_A, r18.b0, 33
        sbbo    &r2, r19, 0, 32
        add     r19, r19, 32
CK_B:
        xin     RXL2_B, &r2, 65
        qbbs    CK_EOF, r31, RX_EOF
        qblt    CK_B, r18.b0, 32
CK_STORE_B:
        sbbo    &r2, r19, 0, 32
        add     r19, r19, 32
        sub     r20, r20, 64
        qbne    CK_A, r20, 0
        add     r23, r23, 1
        ldi     r0, 1
        add     r1, r21, NETM_GOT
        sbco    &r0.b0, c28, r1, 1
        qba     DRAIN_A
CK_EOF:                                 ; fine only for the last bank
        qbne    BAD, r20, 64
        xin     RXL2_B, &r2, 65
        qba     CK_STORE_B
STALE:
        add     r26, r26, 1
        qba     DRAIN_A

; ---- drain until EOF ---------------------------------------------
FOREIGN_A:
        add     r24, r24, 1
        qba     DRAIN_B
FOREIGN_B:
        add     r24, r24, 1
        qba     DRAIN_A
BAD_B:
        add     r25, r25, 1
DRAIN_A:
        xin     RXL2_A, &r2, 65
        qbbs    END_FRAME, r31, RX_EOF
        qbgt    DRAIN_A, r18.b0, 33
DRAIN_B:
        xin     RXL2_B, &r2, 65
        qbbs    END_FRAME, r31, RX_EOF
        qblt    DRAIN_B, r18.b0, 32
        qba     DRAIN_A

BAD:                                    ; EOF already seen
        add     r25, r25, 1
END_FRAME:
        ; exactly once and at once: a second reset after the counters hit the
        ; start of the next frame and cost up to 6 % of all frames (measured
        ; on LP-AM243, 2026-12-22)
        or      r31.b2, r31.b2, RX_RESET
        add     r22, r22, 1
        zero    &r1, 4
        mov     r1.b0, r18.b0
        sbco    &r1, c28, NETM_RX_EOF_POS, 4
        sbco    &r22, c28, NETM_FRAMES, 24
        qba     WAIT_A

; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
;
; net_shared.inc - image upload: frame layout and the mailbox at the start of
; ICSSG1 shared RAM (PRU local 0x10000 = C28, R5F 0x30090000). Mirrored in
; mcuplus/net_shared.h (tests/test_net.py compares them) and
; pc_app/src/proto.rs (its own test compares that one).
; Layout and rules: docs/design.md

    .if !$isdefed("____net_shared_inc")
____net_shared_inc  .set 1

NET_PORT            .set 5005
NET_MAGIC           .set 0x4B45         ; "EK"
NET_VERSION         .set 1
NET_T_CHUNK         .set 1
NET_T_REQUEST       .set 2
NET_T_REPLY         .set 3

NET_CHUNKS          .set 150
NET_CHUNK_BYTES     .set 1280
NET_UDP_CHUNK       .set 1310           ; UDP length: 8 + 22 + 1280
NET_UDP_REQUEST     .set 30             ; 8 + 22
NET_UDP_REPLY       .set 94             ; 8 + 86

; board MAC 02:00:5D:4D:00:01, as in the electronica example
NET_MAC_LO          .set 0x4D5D0002     ; bytes 0..3
NET_MAC_HI          .set 0x0100         ; bytes 4..5

; --- mailbox offsets
NETM_RX_READY       .set 0x00           ; PRU1: NET_MAGIC once it runs
NETM_RX_ADDR        .set 0x04           ; R5F: buffer for the chunks
NETM_RX_ID          .set 0x08           ; R5F: accepted upload id, 0 = none
NETM_REQ_FULL       .set 0x0C           ; PRU1 sets, R5F clears
NETM_TX_GO          .set 0x10           ; R5F sets, PRU0 clears
NETM_TX_READY       .set 0x14           ; PRU0: NET_MAGIC once it runs
NETM_TX_COUNT       .set 0x18           ; PRU0: replies sent
NETM_RX_EOF_POS     .set 0x1C           ; PRU1: FIFO position at the last EOF
NETM_FRAMES         .set 0x20           ; PRU1: all frames
NETM_CHUNKS         .set 0x24           ; PRU1: chunks stored
NETM_FOREIGN        .set 0x28           ; PRU1: not for this program
NETM_BAD            .set 0x2C           ; PRU1: malformed, cut short, too late
NETM_STALE          .set 0x30           ; PRU1: chunk of another upload
NETM_REQ_LOST       .set 0x34           ; PRU1: request while REQ_FULL
NETM_GOT            .set 0x40           ; PRU1: one byte per chunk, 1 = stored
NETM_REQ            .set 0x100          ; frame bytes 0..63 of a request
NETM_TX             .set 0x140          ; 128-byte reply frame
NETM_SIZE           .set 0x1C0

    .endif

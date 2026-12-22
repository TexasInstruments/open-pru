# eink_display: design of the image upload

## Goal

Pick an image on the PC, see how the six-colour panel will show it, press
Send, and the panel shows it. The PC program also has a command line, so that
other programs can send images.

Not included: slideshows, scheduled updates, boot from flash.

## Approaches

| | Plus | Minus |
|---|---|---|
| **A. UDP broadcast, own PRU firmware (chosen)** | normal sockets, no root; reuses the port set-up and receive loop of the electronica 2026 example `pdm_audio_eth` | UDP header handling is new |
| B. Raw Ethernet as in that example | least new firmware | `sudo setcap` after every PC build |
| C. TI lwIP / TI ICSSG firmware | full TCP/IP | replaces the PRU firmware of this project, largest change |

## Parts

| Core | Job |
|---|---|
| ICSSG1 PRU1 `icss_g1_pru1_fw/main.asm` | filter frames, store image chunks straight into MSRAM, hand requests to the R5F |
| ICSSG1 PRU0 `icss_g1_pru0_fw/main.asm` | send the 128-byte reply that the R5F built |
| R5F `upload.c` | plain C, no SDK calls: requests, completeness, CRC-32, 180 s rule. Also compiled on the PC for the tests |
| R5F `eink_main.c`, `eth_init.c` | bring-up (port 1, RGMII2, J18, PHY 15), glue to the PRUs |
| ICSSG0 PRU0 `icss_g0_pru0_fw/main.asm` | display driver |
| PC `pc_app/` | Rust: window and command line |

## Frames

UDP port 5005, IPv4 without options, the fields of the payload little-endian. The PC sends to
the subnet broadcast address of the wired port (no ARP needed). The board
answers to the MAC, IP and port the request came from; its own IP is the PC's
with host byte 240 (241 if the PC is 240). Nothing has to be configured if
the PC's port has a network mask of /24 or shorter.

The payload header is 22 bytes so that image data starts at frame byte 64, on
a receive-bank border.

| Frame byte | Chunk (type 1) | Request (type 2) | Reply (type 3) |
|---|---|---|---|
| 42 u16 | magic 0x4B45 | same | same |
| 44 u8, 45 u8 | version 1, type | same | same |
| 46 u16 | chunk index 0..149 | command | result |
| 48 u32 | upload id | upload id | upload id |
| 52 u32 | 0 | token | token |
| 56 u32 | 0 | CRC-32 (commit) | see `net_shared.h` |
| 60 u16, 62 u16 | 0 | flags (bit 0: show now), check sum | see `net_shared.h` |
| 64 .. | 1280 data bytes | | status, missing-chunk bitmap |

Commands: 1 status, 2 begin, 3 commit, 4 show now. All can be repeated safely,
so the PC simply repeats a request that got no answer. The board ignores a
request whose check sum (low half of the CRC-32 over bytes 42..61) is wrong:
the PRU does not check the CRC of the Ethernet frame.

Upload: begin -> 150 chunks -> commit. The commit reply lists missing chunks;
the PC sends those again and commits again. The R5F accepts the image only if
the CRC-32 over all 192000 bytes matches.

## Buffers and the 180 s rule

Two buffers: one is being shown, one receives. An accepted image waits in the
receive buffer until 180 s have passed since the last refresh ended, then the
buffers swap. A new upload replaces a waiting image. "Show now" skips the wait
but never interrupts a running refresh. The board does not know when the panel
was last refreshed before it started, so the 180 s also count from start-up.

## Tests

1. The PRU programs in the pru-simulator with a model of the receive FIFO.
2. The real PC program against a fake board: the real `upload.c` behind a UDP
   socket on 127.0.0.1 that loses, repeats and damages packets.
3. Image conversion unit tests.
4. On the board: link, repeated uploads with counters, then pictures.

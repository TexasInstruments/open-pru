; SPDX-License-Identifier: BSD-3-Clause
; Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
;
; epd_shared.inc - mailbox between the R5F and ICSSG0 PRU0.
; Lives at the start of ICSSG0 shared RAM (PRU local 0x10000 = C28, R5F
; 0x30010000). Mirrored in mcuplus/epd_shared.h; tests/test_firmware.py
; checks that both files agree.

    .if !$isdefed("____epd_shared_inc")
____epd_shared_inc  .set 1

EPD_MAGIC_VALUE     .set 0x31445045     ; "EPD1", little endian

; offsets
EPD_MAGIC           .set 0x00           ; PRU: written once it is ready
EPD_CMD             .set 0x04           ; host: EPD_CMD_*, PRU clears it
EPD_FRAME_ADDR      .set 0x08           ; host: global address of the frame
EPD_FRAME_LEN       .set 0x0C           ; host: bytes to send
EPD_PHASE           .set 0x10           ; PRU: EPD_PH_*, progress
EPD_ERROR           .set 0x14           ; PRU: 0, or EPD_ERR_*
EPD_DONE_COUNT      .set 0x18           ; PRU: +1 when a command has ended
EPD_MS_RESET        .set 0x1C           ; PRU: BUSY time after reset, ms
EPD_MS_PWR_ON       .set 0x20           ; PRU: BUSY time of the last 0x04, ms
EPD_MS_REFRESH      .set 0x24           ; PRU: BUSY time of 0x12, ms
EPD_MS_PWR_OFF      .set 0x28           ; PRU: BUSY time of 0x02, ms

; commands
EPD_CMD_NONE        .set 0
EPD_CMD_SHOW        .set 1              ; power up, send, refresh, power off

; phases. After a time-out EPD_PHASE keeps the phase that failed.
EPD_PH_OFF          .set 0              ; panel unpowered, waiting
EPD_PH_RESET        .set 1
EPD_PH_INIT         .set 2
EPD_PH_DATA         .set 3
EPD_PH_POWER_ON     .set 4
EPD_PH_REFRESH      .set 5
EPD_PH_POWER_OFF    .set 6
EPD_PH_SLEEP        .set 7

; errors
EPD_ERR_NONE        .set 0
EPD_ERR_ARG         .set 1              ; unknown command or zero length
EPD_ERR_BUSY        .set 2              ; BUSY stayed low (time-out)
EPD_ERR_SHORT       .set 3              ; refresh ended in under 1 s

    .endif

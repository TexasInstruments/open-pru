/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * net_shared.h - C mirror of firmware/net_shared.inc (see there), plus the
 * request and reply fields that only the R5F and the PC use.
 */
#ifndef NET_SHARED_H_
#define NET_SHARED_H_

#define NET_PORT            5005
#define NET_MAGIC           0x4B45
#define NET_VERSION         1
#define NET_T_CHUNK         1
#define NET_T_REQUEST       2
#define NET_T_REPLY         3
#define NET_CHUNKS          150
#define NET_CHUNK_BYTES     1280
#define NET_UDP_CHUNK       1310
#define NET_UDP_REQUEST     30
#define NET_UDP_REPLY       94
#define NET_MAC_LO          0x4D5D0002
#define NET_MAC_HI          0x0100
#define NETM_RX_READY       0x00
#define NETM_RX_ADDR        0x04
#define NETM_RX_ID          0x08
#define NETM_REQ_FULL       0x0C
#define NETM_TX_GO          0x10
#define NETM_TX_READY       0x14
#define NETM_TX_COUNT       0x18
#define NETM_RX_EOF_POS     0x1C
#define NETM_FRAMES         0x20
#define NETM_CHUNKS         0x24
#define NETM_FOREIGN        0x28
#define NETM_BAD            0x2C
#define NETM_STALE          0x30
#define NETM_REQ_LOST       0x34
#define NETM_GOT            0x40
#define NETM_REQ            0x100
#define NETM_TX             0x140
#define NETM_SIZE           0x1C0

/* commands (request bytes 46..47) */
#define NET_CMD_STATUS      1
#define NET_CMD_BEGIN       2
#define NET_CMD_COMMIT      3
#define NET_CMD_NOW         4
#define NET_FLAG_NOW        1

/* results (reply bytes 46..47) */
#define NET_R_OK            0
#define NET_R_MISSING       1   /* commit: see the bitmap, send those again */
#define NET_R_CRC           2   /* commit: damaged, send everything again */
#define NET_R_ID            3   /* commit: this upload is not open */
#define NET_R_ARG           4   /* unknown command or bad argument */

/* offsets in the frame; all fields little endian */
#define NET_F_MAGIC         42
#define NET_F_VERSION       44
#define NET_F_TYPE          45
#define NET_F_CMD           46  /* u16 command, result or chunk index */
#define NET_F_ID            48  /* u32 upload id */
#define NET_F_TOKEN         52  /* u32 echoed in the reply */
#define NET_F_CRC           56  /* u32 request: CRC-32 of the image */
#define NET_F_FLAGS         60  /* u16 request: NET_FLAG_* */
#define NET_F_CHECK         62  /* u16 request: low half of the CRC-32 over
                                   frame bytes 42..61 */
#define NET_F_STATE         56  /* u8  reply: NET_S_* */
#define NET_F_PHASE         57  /* u8  reply: EPD_PH_* */
#define NET_F_ERROR         58  /* u16 reply: EPD_ERR_* of the last refresh */
#define NET_F_WAIT_MS       60  /* u32 reply: until the waiting image shows */
#define NET_F_SHOWN         64  /* u32 reply: refreshes since start */
#define NET_F_MISSING       68  /* u16 reply: chunks missing (commit) */
#define NET_F_SHOWN_ID      72  /* u32 reply: upload id on the panel */
#define NET_F_REFRESH_MS    76  /* u32 reply: length of the last refresh */
#define NET_F_BITMAP        80  /* 20 bytes reply: bit n = chunk n missing */
#define NET_F_FRAMES        100 /* u32 reply: PRU1 counters from here on */
#define NET_F_CHUNKS        104
#define NET_F_FOREIGN       108
#define NET_F_BAD           112
#define NET_F_STALE         116
#define NET_F_REQ_LOST      120
#define NET_REPLY_BYTES     128

/* panel states */
#define NET_S_IDLE          0
#define NET_S_WAITING       1   /* an image waits for its turn */
#define NET_S_SHOWING       2

#endif /* NET_SHARED_H_ */

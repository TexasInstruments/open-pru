/*
 *  Copyright (C) 2026 Texas Instruments Incorporated
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions
 *  are met:
 *
 *    Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *
 *    Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the
 *    distribution.
 *
 *    Neither the name of Texas Instruments Incorporated nor the names of
 *    its contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 *  A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 *  OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 *  SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 *  LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 *  DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 *  THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 *  (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 *  OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * Shared RAM ABI between the R5F host driver and the PRU0 firmware of the
 * async 4-bit MCU interface example. All offsets are from the start of the
 * PRU-ICSS Shared RAM (PRU local address 0x0001_0000; the PRU reaches it
 * through C28 after it sets CTPPR0.c28_pointer = 0x0100).
 *
 * The same values are set in firmware/main.asm ("Shared RAM ABI" block);
 * keep the two in step.
 *
 *  0x0000  u32 head      ring index the host fills next   (host writes)
 *  0x0004  u32 tail      ring index the PRU serves next   (PRU writes)
 *  0x0008  u32 fw_id     ASYNC4_FW_ID once the PRU runs   (PRU writes)
 *  0x000C  u32 reserved
 *  0x0010  descriptor ring, ASYNC4_RING_SIZE x 16 bytes
 *  0x0200  data pool, ASYNC4_POOL_SIZE bytes
 *
 * Ring protocol (single producer = host, single consumer = PRU):
 *  - head == tail: empty. (head + 1) % ASYNC4_RING_SIZE == tail: full.
 *  - Host: fill descriptor[head] (status = ASYNC4_ST_PENDING), memory
 *    barrier, then head = (head + 1) % ASYNC4_RING_SIZE.
 *  - PRU: validate descriptor[tail], run it (or reject it without touching
 *    the bus), write status = (seq << 16) | code, then advance tail.
 *  - The host detects completion from the status word of its own
 *    descriptor, not from tail.
 *  - Start-up: the host initialises the whole header and ring (head = tail =
 *    0) before it starts the PRU. The PRU resumes at the tail it finds.
 *  - Restart: initialise the ring again before every PRU restart. A PRU
 *    stopped after a bus transfer but before it advanced tail would
 *    otherwise run that descriptor again.
 */

#ifndef ASYNC4_IF_ABI_H_
#define ASYNC4_IF_ABI_H_

#include <stdint.h>

#define ASYNC4_OFF_HEAD         (0x0000U)
#define ASYNC4_OFF_TAIL         (0x0004U)
#define ASYNC4_OFF_FW_ID        (0x0008U)
#define ASYNC4_OFF_RING         (0x0010U)
#define ASYNC4_RING_SIZE        (16U)
#define ASYNC4_DESC_SIZE        (16U)
#define ASYNC4_POOL_OFF         (0x0200U)
#define ASYNC4_POOL_SIZE        (0x4000U)
#define ASYNC4_SHM_SIZE         (0x8000U)   /* AM261x ICSSM Shared RAM */
/* Default MAX_LEN of the firmware; a firmware built with another MAX_LEN
 * rejects longer descriptors with ASYNC4_ST_ERR_LEN. */
#define ASYNC4_MAX_LEN          (4096U)
#define ASYNC4_FW_ID            (0x34A50001U)

#define ASYNC4_CMD_WRITE        (0U)    /* PRU -> device */
#define ASYNC4_CMD_READ         (1U)    /* device -> PRU */

/* Status word: (seq << ASYNC4_STATUS_SEQ_SHIFT) | code */
#define ASYNC4_STATUS_SEQ_SHIFT (16U)
#define ASYNC4_STATUS_CODE_MASK (0xFFU)
#define ASYNC4_SEQ_MASK         (0xFFFFU)   /* descriptor seq is 16 bits */

#define ASYNC4_ST_PENDING       (0x00U)
#define ASYNC4_ST_OK            (0x01U)
#define ASYNC4_ST_ERR_LEN       (0x81U) /* len == 0 or len > MAX_LEN */
#define ASYNC4_ST_ERR_RANGE     (0x82U) /* buf_offset + len > POOL_SIZE */
#define ASYNC4_ST_ERR_CMD       (0x83U) /* unknown cmd */
#define ASYNC4_ST_ERR_WAIT      (0x84U) /* WAIT_N low for WAIT_TIMEOUT_US */

/* One ring entry (16 bytes, little endian) */
typedef struct
{
    uint8_t  cmd;           /* ASYNC4_CMD_WRITE or ASYNC4_CMD_READ */
    uint8_t  rsvd0;
    uint16_t len;           /* bytes, 1..MAX_LEN */
    uint16_t buf_offset;    /* from the start of the pool */
    uint16_t rsvd1;
    uint16_t seq;           /* host sequence number, echoed in status */
    uint16_t rsvd2;
    uint32_t status;        /* (seq << 16) | ASYNC4_ST_*, written by the PRU */
} Async4If_Desc;

typedef struct
{
    uint32_t      head;
    uint32_t      tail;
    uint32_t      fw_id;
    uint32_t      rsvd;
    Async4If_Desc ring[ASYNC4_RING_SIZE];
} Async4If_Shm;

/* Compile-time layout checks (C99) */
typedef char Async4If_descSizeCheck[
    (sizeof(Async4If_Desc) == ASYNC4_DESC_SIZE) ? 1 : -1];
typedef char Async4If_ringOffCheck[
    (sizeof(Async4If_Shm) ==
     (ASYNC4_OFF_RING + (ASYNC4_RING_SIZE * ASYNC4_DESC_SIZE))) ? 1 : -1];
typedef char Async4If_poolOffCheck[
    (sizeof(Async4If_Shm) <= ASYNC4_POOL_OFF) ? 1 : -1];
/* + 1: the PRU write burst reads one byte past the end of its buffer */
typedef char Async4If_poolEndCheck[
    ((ASYNC4_POOL_OFF + ASYNC4_POOL_SIZE + 1U) <= ASYNC4_SHM_SIZE) ? 1 : -1];

#endif /* ASYNC4_IF_ABI_H_ */

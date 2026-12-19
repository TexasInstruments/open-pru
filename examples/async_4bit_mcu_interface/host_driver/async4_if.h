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
 * R5F host driver for the async 4-bit MCU interface PRU firmware.
 *
 * Portable C99. No SDK calls: the caller passes the R5F address of the
 * PRU-ICSS Shared RAM (for example from the PRUICSS driver) and loads and
 * starts the PRU itself, after Async4If_init().
 *
 * The Shared RAM must be mapped as Device or Strongly-ordered (non-cached)
 * memory in the R5F MPU; the driver orders its accesses with a DMB only.
 */

#ifndef ASYNC4_IF_H_
#define ASYNC4_IF_H_

#include <stdint.h>
#include "../include/async4_if_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes (negative = error) */
#define ASYNC4_IF_OK            (0)
#define ASYNC4_IF_E_PARAM       (-1)
#define ASYNC4_IF_E_FULL        (-2)
#define ASYNC4_IF_E_STALE       (-3)    /* the ticket's slot was reused */
#define ASYNC4_IF_E_TIMEOUT     (-4)

typedef struct
{
    volatile Async4If_Shm *shm;     /* header and ring */
    volatile uint8_t      *pool;    /* data pool */
    uint32_t               head;    /* host copy of head */
    uint16_t               seq;     /* last sequence number used */
} Async4If_Handle;

/* Identifies one submitted descriptor */
typedef struct
{
    uint32_t slot;
    uint16_t seq;
} Async4If_Ticket;

/*
 * Initialise the header and the ring. Must be called before the PRU is
 * started (the PRU resumes at the tail it finds and never resets it).
 * shm_base: R5F address of the PRU-ICSS Shared RAM.
 */
int32_t Async4If_init(Async4If_Handle *h, void *shm_base);

/* 1 once the firmware has written ASYNC4_FW_ID, else 0 */
int32_t Async4If_isRunning(const Async4If_Handle *h);

/* Pointer to the data pool (ASYNC4_POOL_SIZE bytes) */
volatile uint8_t *Async4If_pool(const Async4If_Handle *h);

/*
 * Queue one transfer. For ASYNC4_CMD_WRITE the payload must already be in
 * the pool at buf_offset. Returns ASYNC4_IF_E_FULL if the ring is full.
 * The driver does not check len against the firmware's MAX_LEN or the pool
 * bounds on purpose: the PRU validates every descriptor itself.
 */
int32_t Async4If_submit(Async4If_Handle *h, uint8_t cmd, uint16_t buf_offset,
                        uint16_t len, Async4If_Ticket *ticket);

/*
 * Completion state of a ticket: ASYNC4_ST_PENDING, ASYNC4_ST_OK or an
 * ASYNC4_ST_ERR_* code (all >= 0), or ASYNC4_IF_E_STALE if the slot has
 * been reused by a later submission. Correct however late it is called,
 * as long as the slot has not been reused.
 */
int32_t Async4If_poll(const Async4If_Handle *h, const Async4If_Ticket *ticket);

/* Poll until the ticket completes or max_polls polls have been made */
int32_t Async4If_wait(const Async4If_Handle *h, const Async4If_Ticket *ticket,
                      uint32_t max_polls);

#ifdef __cplusplus
}
#endif

#endif /* ASYNC4_IF_H_ */

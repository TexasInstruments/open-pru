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
 *
 * Preconditions for every call except Async4If_init(): the handle has been
 * set up by a successful Async4If_init() and the Shared RAM is still mapped.
 * The functions return ASYNC4_IF_E_PARAM for a NULL handle, a handle with
 * no Shared RAM, or a NULL ticket; they cannot detect an uninitialised
 * (garbage) handle.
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
    uint32_t               seq;     /* submissions since init; the low 16
                                     * bits go in the descriptor */
} Async4If_Handle;

/* Identifies one submitted descriptor */
typedef struct
{
    uint32_t slot;
    uint32_t seq;      /* Async4If_Handle.seq of this submission */
} Async4If_Ticket;

/*
 * Initialise the header and the ring. Must be called before the PRU is
 * started (the PRU resumes at the tail it finds and never resets it), and
 * again before every restart of the PRU (use Async4If_reset() to keep
 * earlier tickets detectable as stale).
 * shm_base: R5F address of the PRU-ICSS Shared RAM, not NULL, with at least
 * ASYNC4_POOL_OFF + ASYNC4_POOL_SIZE + 1 bytes mapped (the whole
 * ASYNC4_SHM_SIZE on AM261x).
 * Returns ASYNC4_IF_OK, or ASYNC4_IF_E_PARAM if h or shm_base is NULL.
 *
 *   head = tail = 0, fw_id = 0
 *   for each slot: clear the descriptor, status = ASYNC4_ST_PENDING
 *   DMB
 */
int32_t Async4If_init(Async4If_Handle *h, void *shm_base);

/*
 * Re-initialise the ring of an initialised handle before a PRU restart.
 * Same as Async4If_init() on the same Shared RAM, but the submission count
 * keeps running, so every ticket issued before the reset polls as
 * ASYNC4_IF_E_STALE instead of matching a new transfer in the same slot.
 *
 *   next = seq + RING_SIZE; Async4If_init(h, h.shm); seq = next
 */
int32_t Async4If_reset(Async4If_Handle *h);

/* 1 once the firmware has written ASYNC4_FW_ID, else 0 */
int32_t Async4If_isRunning(const Async4If_Handle *h);

/* Pointer to the data pool (ASYNC4_POOL_SIZE bytes) */
volatile uint8_t *Async4If_pool(const Async4If_Handle *h);

/*
 * Queue one transfer. For ASYNC4_CMD_WRITE the payload must already be in
 * the pool at buf_offset. Returns ASYNC4_IF_E_FULL if the ring is full.
 * The driver does not check len against the firmware's MAX_LEN or the pool
 * bounds on purpose: the PRU validates every descriptor itself.
 * The ticket is written only when the call returns ASYNC4_IF_OK.
 *
 *   if (head + 1) % RING_SIZE == tail: return ASYNC4_IF_E_FULL
 *   DMB                          (payload visible before the descriptor)
 *   seq = seq + 1
 *   ring[head] = {cmd, len, buf_offset, seq & 0xFFFF,
 *                 status = ASYNC4_ST_PENDING}
 *   DMB                          (descriptor visible before head)
 *   head = (head + 1) % RING_SIZE; publish head
 *   ticket = {slot, seq}
 */
int32_t Async4If_submit(Async4If_Handle *h, uint8_t cmd, uint16_t buf_offset,
                        uint16_t len, Async4If_Ticket *ticket);

/*
 * Completion state of a ticket: ASYNC4_ST_PENDING, ASYNC4_ST_OK or an
 * ASYNC4_ST_ERR_* code (all >= 0), or ASYNC4_IF_E_STALE if the slot has
 * been reused by a later submission. Correct however late it is called,
 * as long as the slot has not been reused.
 *
 *   if h.seq - ticket.seq >= RING_SIZE: return ASYNC4_IF_E_STALE
 *   status = ring[slot].status
 *   if status >> 16 == ticket.seq & 0xFFFF:
 *       DMB; return status & 0xFF      (read data valid after this)
 *   if ring[slot].seq == ticket.seq & 0xFFFF: return ASYNC4_ST_PENDING
 *   return ASYNC4_IF_E_STALE
 */
int32_t Async4If_poll(const Async4If_Handle *h, const Async4If_Ticket *ticket);

/*
 * Poll until the ticket completes or max_polls polls have been made.
 * Returns the completion code, ASYNC4_IF_E_STALE, or ASYNC4_IF_E_TIMEOUT.
 *
 *   repeat up to max_polls times:
 *       st = Async4If_poll(); if st != ASYNC4_ST_PENDING: return st
 *   return ASYNC4_IF_E_TIMEOUT
 */
int32_t Async4If_wait(const Async4If_Handle *h, const Async4If_Ticket *ticket,
                      uint32_t max_polls);

#ifdef __cplusplus
}
#endif

#endif /* ASYNC4_IF_H_ */

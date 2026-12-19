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

#include <stddef.h>
#include "async4_if.h"

/* Data memory barrier: orders the descriptor stores before the head store.
 * Can be overridden at build time (for example for a host-side unit test). */
#ifndef ASYNC4_IF_DMB
#define ASYNC4_IF_DMB()     __asm__ volatile ("dmb" ::: "memory")
#endif

int32_t Async4If_init(Async4If_Handle *h, void *shm_base)
{
    uint32_t i;
    volatile Async4If_Shm *shm;

    if ((h == NULL) || (shm_base == NULL))
    {
        return ASYNC4_IF_E_PARAM;
    }
    shm = (volatile Async4If_Shm *)shm_base;
    h->shm  = shm;
    h->pool = (volatile uint8_t *)shm_base + ASYNC4_POOL_OFF;
    h->head = 0U;
    h->seq  = 0U;

    shm->head  = 0U;
    shm->tail  = 0U;
    shm->fw_id = 0U;
    shm->rsvd  = 0U;
    for (i = 0U; i < ASYNC4_RING_SIZE; i++)
    {
        shm->ring[i].cmd        = 0U;
        shm->ring[i].rsvd0      = 0U;
        shm->ring[i].len        = 0U;
        shm->ring[i].buf_offset = 0U;
        shm->ring[i].rsvd1      = 0U;
        shm->ring[i].seq        = 0U;
        shm->ring[i].rsvd2      = 0U;
        shm->ring[i].status     = ASYNC4_ST_PENDING;
    }
    ASYNC4_IF_DMB();
    return ASYNC4_IF_OK;
}

int32_t Async4If_reset(Async4If_Handle *h)
{
    uint32_t next;
    int32_t ret;

    if ((h == NULL) || (h->shm == NULL))
    {
        return ASYNC4_IF_E_PARAM;
    }
    /* Keep counting: every ticket issued before the reset is now at least
     * ASYNC4_RING_SIZE submissions old, so Async4If_poll() reports it
     * stale. */
    next = h->seq + ASYNC4_RING_SIZE;
    ret = Async4If_init(h, (void *)(uintptr_t)h->shm);
    h->seq = next;
    return ret;
}

int32_t Async4If_isRunning(const Async4If_Handle *h)
{
    return ((h != NULL) && (h->shm != NULL) &&
            (h->shm->fw_id == ASYNC4_FW_ID)) ? 1 : 0;
}

volatile uint8_t *Async4If_pool(const Async4If_Handle *h)
{
    return (h != NULL) ? h->pool : NULL;
}

int32_t Async4If_submit(Async4If_Handle *h, uint8_t cmd, uint16_t buf_offset,
                        uint16_t len, Async4If_Ticket *ticket)
{
    uint32_t slot;
    uint32_t next;
    volatile Async4If_Desc *d;

    if ((h == NULL) || (h->shm == NULL) || (ticket == NULL))
    {
        return ASYNC4_IF_E_PARAM;
    }
    slot = h->head;
    next = (slot + 1U) % ASYNC4_RING_SIZE;
    if (next == h->shm->tail)
    {
        return ASYNC4_IF_E_FULL;
    }
    /* The pool payload (writes) and this descriptor must be visible to the
     * PRU before head moves. */
    ASYNC4_IF_DMB();
    h->seq = h->seq + 1U;
    d = &h->shm->ring[slot];
    d->cmd        = cmd;
    d->rsvd0      = 0U;
    d->len        = len;
    d->buf_offset = buf_offset;
    d->rsvd1      = 0U;
    d->seq        = (uint16_t)(h->seq & ASYNC4_SEQ_MASK);
    d->rsvd2      = 0U;
    d->status     = ASYNC4_ST_PENDING;
    ASYNC4_IF_DMB();
    h->shm->head = next;
    h->head = next;
    ticket->slot = slot;
    ticket->seq  = h->seq;
    return ASYNC4_IF_OK;
}

int32_t Async4If_poll(const Async4If_Handle *h, const Async4If_Ticket *ticket)
{
    volatile const Async4If_Desc *d;
    uint32_t status;
    uint32_t seq16;
    int32_t ret;

    if ((h == NULL) || (h->shm == NULL) || (ticket == NULL) ||
        (ticket->slot >= ASYNC4_RING_SIZE))
    {
        return ASYNC4_IF_E_PARAM;
    }
    /* The 16-bit sequence in the descriptor repeats every 65536 submissions,
     * so decide staleness from the 32-bit count first: submission n + 16
     * reuses the slot of submission n. */
    if ((uint32_t)(h->seq - ticket->seq) >= ASYNC4_RING_SIZE)
    {
        return ASYNC4_IF_E_STALE;
    }
    seq16 = ticket->seq & ASYNC4_SEQ_MASK;
    d = &h->shm->ring[ticket->slot];
    status = d->status;
    if ((status >> ASYNC4_STATUS_SEQ_SHIFT) == seq16)
    {
        /* The PRU wrote this status for this submission */
        ret = (int32_t)(status & ASYNC4_STATUS_CODE_MASK);
        ASYNC4_IF_DMB();    /* read data is read only after the status */
    }
    else if ((uint32_t)d->seq == seq16)
    {
        ret = (int32_t)ASYNC4_ST_PENDING;
    }
    else
    {
        ret = ASYNC4_IF_E_STALE;
    }
    return ret;
}

int32_t Async4If_wait(const Async4If_Handle *h, const Async4If_Ticket *ticket,
                      uint32_t max_polls)
{
    uint32_t n;
    int32_t st = ASYNC4_IF_E_TIMEOUT;

    for (n = 0U; n < max_polls; n++)
    {
        st = Async4If_poll(h, ticket);
        if (st != (int32_t)ASYNC4_ST_PENDING)
        {
            break;
        }
    }
    if (st == (int32_t)ASYNC4_ST_PENDING)
    {
        st = ASYNC4_IF_E_TIMEOUT;
    }
    return st;
}

/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * upload.c - see upload.h and docs/design.md
 */
#include <stddef.h>
#include <string.h>
#include "net_shared.h"
#include "upload.h"

static const uint8_t BOARD_MAC[6] = {
    NET_MAC_LO & 0xFFU, (NET_MAC_LO >> 8) & 0xFFU, (NET_MAC_LO >> 16) & 0xFFU,
    (NET_MAC_LO >> 24) & 0xFFU, NET_MAC_HI & 0xFFU, (NET_MAC_HI >> 8) & 0xFFU,
};

static uint32_t get16(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t get32(const uint8_t *p)
{
    return get16(p) | (get16(p + 2) << 16);
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

/* CRC-32 as in zlib and Ethernet, four bits at a time */
static uint32_t crc32(const uint8_t *p, uint32_t bytes)
{
    static const uint32_t TABLE[16] = {
        0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU,
        0x76DC4190U, 0x6B6B51F4U, 0x4DB26158U, 0x5005713CU,
        0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU,
        0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU,
    };
    uint32_t crc = 0xFFFFFFFFU;

    while (bytes-- != 0U)
    {
        crc ^= *p++;
        crc = TABLE[crc & 15U] ^ (crc >> 4);
        crc = TABLE[crc & 15U] ^ (crc >> 4);
    }
    return ~crc;
}

/* Ethernet, IPv4 and UDP header of the reply, addresses from the request */
static void reply_headers(const uint8_t *req, uint8_t *reply)
{
    uint32_t sum = 0U;
    uint32_t i;

    memcpy(&reply[0], &req[6], 6);
    memcpy(&reply[6], BOARD_MAC, 6);
    reply[12] = 0x08U;
    reply[14] = 0x45U;
    reply[17] = NET_REPLY_BYTES - 14U;
    reply[22] = 64U;                    /* time to live */
    reply[23] = 17U;                    /* UDP */
    /* our address: the PC's network, host byte 240 */
    memcpy(&reply[26], &req[26], 3);
    reply[29] = (req[29] == 240U) ? 241U : 240U;
    memcpy(&reply[30], &req[26], 4);
    for (i = 14U; i < 34U; i += 2U)
    {
        sum += ((uint32_t)reply[i] << 8) | reply[i + 1U];
    }
    sum = (sum & 0xFFFFU) + (sum >> 16);
    sum = ~(sum + (sum >> 16));
    reply[24] = (uint8_t)(sum >> 8);
    reply[25] = (uint8_t)sum;
    reply[34] = (uint8_t)(NET_PORT >> 8);
    reply[35] = (uint8_t)(NET_PORT & 0xFFU);
    memcpy(&reply[36], &req[34], 2);
    reply[39] = NET_UDP_REPLY;          /* UDP checksum 0: not used */
}

static uint32_t begin(Upload *u, uint32_t id)
{
    if (id == 0U)
    {
        return NET_R_ARG;
    }
    if ((id != u->rx_id) && (id != u->last_id))     /* else: repeated */
    {
        u->waiting = 0U;                /* the new image replaces it */
        u->force = 0U;
        u->rx_id = id;
        u->open(u->buf[u->rx], id);
    }
    return NET_R_OK;
}

static uint32_t commit(Upload *u, uint32_t id, uint32_t crc, uint32_t flags,
                       uint8_t *reply)
{
    uint32_t missing = 0U;
    uint32_t i;

    if ((id != 0U) && (id == u->last_id))
    {
        return NET_R_OK;                /* repeated */
    }
    if ((id == 0U) || (id != u->rx_id))
    {
        return NET_R_ID;
    }
    for (i = 0U; i < NET_CHUNKS; i++)
    {
        if (u->got[i] == 0U)
        {
            reply[NET_F_BITMAP + (i >> 3)] |= (uint8_t)(1U << (i & 7U));
            missing++;
        }
    }
    put16(&reply[NET_F_MISSING], missing);
    if (missing != 0U)
    {
        return NET_R_MISSING;
    }
    u->sync(u->buf[u->rx], UP_FRAME_BYTES);
    if (crc32(u->buf[u->rx], UP_FRAME_BYTES) != crc)
    {
        u->open(u->buf[u->rx], id);
        return NET_R_CRC;
    }
    u->open(u->buf[u->rx], 0U);
    u->rx_id = 0U;
    u->last_id = id;
    u->waiting = 1U;
    u->force = (uint8_t)(flags & NET_FLAG_NOW);
    return NET_R_OK;
}

static uint32_t wait_ms(const Upload *u, uint64_t now)
{
    uint64_t gone = now - u->gap_start;

    return (u->force || (gone >= UP_MIN_GAP_MS)) ? 0U
           : (uint32_t)(UP_MIN_GAP_MS - gone);
}

void upload_init(Upload *u, uint64_t now)
{
    u->phase = 0U;
    u->rx = 0U;
    u->rx_id = 0U;
    u->last_id = 0U;
    u->shown_id = 0U;
    u->shown = 0U;
    u->refresh_ms = 0U;
    u->error = 0U;
    u->gap_start = now;
    u->waiting = 0U;
    u->showing = 0U;
    u->force = 0U;
}

int upload_request(Upload *u, const uint8_t *req, uint8_t *reply,
                   uint64_t now)
{
    uint32_t id = get32(&req[NET_F_ID]);
    uint32_t result = NET_R_OK;

    /* the PRU does not check the CRC of the Ethernet frame */
    if ((crc32(&req[NET_F_MAGIC], NET_F_CHECK - NET_F_MAGIC) & 0xFFFFU)
        != get16(&req[NET_F_CHECK]))
    {
        return 0;
    }
    memset(reply, 0, NET_REPLY_BYTES);
    reply_headers(req, reply);

    switch (get16(&req[NET_F_CMD]))
    {
        case NET_CMD_STATUS:
            break;
        case NET_CMD_BEGIN:
            result = begin(u, id);
            break;
        case NET_CMD_COMMIT:
            result = commit(u, id, get32(&req[NET_F_CRC]),
                            get16(&req[NET_F_FLAGS]), reply);
            break;
        case NET_CMD_NOW:
            u->force = u->waiting;
            break;
        default:
            result = NET_R_ARG;
            break;
    }

    put16(&reply[NET_F_MAGIC], NET_MAGIC);
    reply[NET_F_VERSION] = NET_VERSION;
    reply[NET_F_TYPE] = NET_T_REPLY;
    put16(&reply[NET_F_CMD], result);
    put32(&reply[NET_F_ID], id);
    memcpy(&reply[NET_F_TOKEN], &req[NET_F_TOKEN], 4);
    /* an image that waits behind a running refresh is reported as showing;
     * its waiting time starts when the refresh ends */
    reply[NET_F_STATE] = u->showing ? NET_S_SHOWING
                         : (u->waiting ? NET_S_WAITING : NET_S_IDLE);
    reply[NET_F_PHASE] = u->phase;
    put16(&reply[NET_F_ERROR], u->error);
    put32(&reply[NET_F_WAIT_MS], u->showing ? 0U : wait_ms(u, now));
    put32(&reply[NET_F_SHOWN], u->shown);
    put32(&reply[NET_F_SHOWN_ID], u->shown_id);
    put32(&reply[NET_F_REFRESH_MS], u->refresh_ms);
    return 1;
}

const uint8_t *upload_poll(Upload *u, uint64_t now)
{
    const uint8_t *image;

    if (!u->waiting || u->showing || (wait_ms(u, now) != 0U))
    {
        return NULL;
    }
    image = u->buf[u->rx];
    u->rx ^= 1U;
    u->waiting = 0U;
    u->force = 0U;
    u->showing = 1U;
    u->shown_id = u->last_id;
    return image;
}

void upload_shown(Upload *u, uint64_t now, uint32_t error,
                  uint32_t refresh_ms)
{
    u->showing = 0U;
    u->gap_start = now;
    u->error = error;
    u->refresh_ms = refresh_ms;
    u->shown++;
}

/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 *
 * eink_main.c - R5F side of the e-paper display (LP-AM243).
 *
 * ICSSG0 PRU0 drives the panel, ICSSG1 PRU1/PRU0 receive images and send
 * replies over Gigabit Ethernet (J18). This file starts them and connects
 * them to the upload logic in upload.c. Nothing is shown until the PC has
 * sent an image.
 */
#include <stdint.h>
#include <string.h>
#include <kernel/dpl/DebugP.h>
#include <kernel/dpl/ClockP.h>
#include <kernel/dpl/CacheP.h>
#include <drivers/pruicss.h>
#include "ti_drivers_config.h"
#include "ti_drivers_open_close.h"
#include "ti_board_open_close.h"
#include "epd_shared.h"
#include "eth_init.h"
#include "net_shared.h"
#include "upload.h"

#include <pru0_load_bin.h>
#include <pr1_pru0_load_bin.h>
#include <pr1_pru1_load_bin.h>

#define READY_WAIT_US   (100000U)
#define LINK_WAIT_MS    (10000U)
#define POLL_US         (1000U)
#define SHOW_TMO_MS     (90000U)
#define ERR_NO_ANSWER   (255U)          /* PRU0 did not finish in time */
/* the longest frame takes 12 us; a chunk that PRU1 has begun is stored */
#define CHUNK_DONE_US   (50U)

static uint8_t gImage[2][UP_FRAME_BYTES]
    __attribute__((aligned(128), section(".bss.frame")));

static const char *const PHASE_NAME[] = {
    "off", "reset", "init", "image data", "power on", "refresh (about 25 s)",
    "power off", "sleep",
};
static const char *const ERROR_NAME[] = {
    "none", "bad argument", "BUSY stayed low",
    "refresh ended in under 1 s",
};

static uintptr_t gShm;                  /* ICSSG0 shared RAM: display */
static uintptr_t gNet;                  /* ICSSG1 shared RAM: Ethernet */
static Upload gUpload;

static uint32_t rd(uintptr_t base, uint32_t offset)
{
    return *(volatile uint32_t *)(base + offset);
}

static void wr(uintptr_t base, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(base + offset) = value;
}

static uint64_t now_ms(void)
{
    return ClockP_getTimeUsec() / 1000U;
}

static const char *name_of(const char *const *names, uint32_t count,
                           uint32_t index)
{
    return (index < count) ? names[index] : "no answer from PRU0";
}

#define NAME(table, i) name_of(table, sizeof(table) / sizeof(table[0]), i)

/* ---- start-up ---------------------------------------------------------- */

static void display_start(void)
{
    PRUICSS_Handle handle = PRUICSS_open(CONFIG_PRU_ICSS0);
    int32_t status;

    DebugP_assert(handle != NULL);
    gShm = ((const PRUICSS_HwAttrs *)handle->hwAttrs)->sharedDramBase;

    status = PRUICSS_disableCore(handle, PRUICSS_PRU0);
    DebugP_assert(status == SystemP_SUCCESS);

    /* plain GPIO, whatever ran before */
    status = PRUICSS_setGpMuxSelect(handle, PRUICSS_PRU0,
                                    PRUICSS_GP_MUX_SEL_MODE_GP);
    DebugP_assert(status == SystemP_SUCCESS);
    status = PRUICSS_setGpiMode(handle, PRUICSS_PRU0,
                                PRUICSS_GPI_MODE_DIRECT_R31_STATUS);
    DebugP_assert(status == SystemP_SUCCESS);

    wr(gShm, EPD_MAGIC, 0U);
    status = PRUICSS_loadFirmware(handle, PRUICSS_PRU0, PRU0Firmware_0,
                                  sizeof(PRU0Firmware_0));
    DebugP_assert(status == SystemP_SUCCESS);
}

/* Returns 0 when Ethernet is configured, with or without a link */
static int32_t ethernet_start(void)
{
    static const uint8_t CORES[] = {
        PRUICSS_PRU0, PRUICSS_PRU1, PRUICSS_RTU_PRU0, PRUICSS_RTU_PRU1,
        PRUICSS_TX_PRU0, PRUICSS_TX_PRU1,
    };
    PRUICSS_Handle handle = PRUICSS_open(CONFIG_PRU_ICSS1);
    EthLinkInfo link;
    int32_t status;
    uint32_t i;

    DebugP_assert(handle != NULL);
    gNet = ((const PRUICSS_HwAttrs *)handle->hwAttrs)->sharedDramBase;

    for (i = 0U; i < sizeof(CORES); i++)
    {
        status = PRUICSS_disableCore(handle, CORES[i]);
        DebugP_assert(status == SystemP_SUCCESS);
    }
    for (i = 0U; i < NETM_SIZE; i += 4U)
    {
        wr(gNet, i, 0U);
    }

    status = eth_init();
    if (status != ETH_INIT_OK)
    {
        DebugP_log("[NET] FAIL: Ethernet set-up, code %d\r\n", (int)status);
        return status;
    }
    if (eth_wait_for_link(LINK_WAIT_MS, &link) != 0)
    {
        DebugP_log("[NET] no link on J18 yet, waiting for it\r\n");
    }
    else if ((link.speed != 2U) || (link.full == 0U))
    {
        DebugP_log("[NET] FAIL: the link must be 1000 Mbit/s full duplex "
                   "(PHYSTS 0x%04x)\r\n", (unsigned int)link.physts);
    }
    else
    {
        DebugP_log("[NET] link 1000 Mbit/s full duplex after %u ms\r\n",
                   (unsigned int)link.wait_ms);
    }

    status = PRUICSS_loadFirmware(handle, PRUICSS_PRU1, PR1_PRU1Firmware_0,
                                  sizeof(PR1_PRU1Firmware_0));
    DebugP_assert(status == SystemP_SUCCESS);
    status = PRUICSS_loadFirmware(handle, PRUICSS_PRU0, PR1_PRU0Firmware_0,
                                  sizeof(PR1_PRU0Firmware_0));
    DebugP_assert(status == SystemP_SUCCESS);
    return 0;
}

/* ---- upload.c callbacks ------------------------------------------------ */

static void open_upload(uint8_t *buf, uint32_t id)
{
    uint32_t i;

    wr(gNet, NETM_RX_ID, 0U);
    ClockP_usleep(CHUNK_DONE_US);
    for (i = 0U; i < NET_CHUNKS; i++)
    {
        *(volatile uint8_t *)(gNet + NETM_GOT + i) = 0U;
    }
    wr(gNet, NETM_RX_ADDR, (uint32_t)(uintptr_t)buf);
    wr(gNet, NETM_RX_ID, id);
}

static void sync_image(uint8_t *buf, uint32_t bytes)
{
    /* never written by this core, so there is nothing to lose */
    CacheP_inv(buf, bytes, CacheP_TYPE_ALL);
}

/* ---- requests from the PC ---------------------------------------------- */

static void net_poll(void)
{
    uint32_t req[16];
    uint32_t reply[NET_REPLY_BYTES / 4U];
    uint32_t i;

    /* wait for the last reply to leave before building the next one */
    if ((rd(gNet, NETM_REQ_FULL) == 0U) || (rd(gNet, NETM_TX_GO) != 0U))
    {
        return;
    }
    for (i = 0U; i < 16U; i++)
    {
        req[i] = rd(gNet, NETM_REQ + (i * 4U));
    }
    wr(gNet, NETM_REQ_FULL, 0U);

    if (upload_request(&gUpload, (const uint8_t *)req, (uint8_t *)reply,
                       now_ms()) == 0)
    {
        return;
    }
    for (i = 0U; i < 6U; i++)
    {
        reply[(NET_F_FRAMES / 4U) + i] = rd(gNet, NETM_FRAMES + (i * 4U));
    }
    for (i = 0U; i < (NET_REPLY_BYTES / 4U); i++)
    {
        wr(gNet, NETM_TX + (i * 4U), reply[i]);
    }
    wr(gNet, NETM_TX_GO, 1U);
}

/* ---- display ----------------------------------------------------------- */

static void display_poll(void)
{
    static uint64_t start;
    static uint32_t done;
    static uint32_t phase;
    static uint32_t busy;
    uint64_t now = now_ms();
    const uint8_t *image;

    if (busy == 0U)
    {
        image = upload_poll(&gUpload, now);
        if (image != NULL)
        {
            DebugP_log("[EPD] new image\r\n");
            busy = 1U;
            start = now;
            phase = EPD_PH_OFF;
            done = rd(gShm, EPD_DONE_COUNT);
            wr(gShm, EPD_FRAME_ADDR, (uint32_t)(uintptr_t)image);
            wr(gShm, EPD_FRAME_LEN, UP_FRAME_BYTES);
            wr(gShm, EPD_CMD, EPD_CMD_SHOW);
        }
        return;
    }

    if (rd(gShm, EPD_PHASE) != phase)
    {
        phase = rd(gShm, EPD_PHASE);
        gUpload.phase = (uint8_t)phase;
        DebugP_log("[EPD] %6u ms  %s\r\n", (uint32_t)(now - start),
                   NAME(PHASE_NAME, phase));
    }
    if ((rd(gShm, EPD_DONE_COUNT) != done) || ((now - start) > SHOW_TMO_MS))
    {
        uint32_t error = (rd(gShm, EPD_DONE_COUNT) != done)
                         ? rd(gShm, EPD_ERROR) : ERR_NO_ANSWER;

        busy = 0U;
        gUpload.phase = (uint8_t)phase;
        upload_shown(&gUpload, now, error, rd(gShm, EPD_MS_REFRESH));
        if (error == EPD_ERR_NONE)
        {
            DebugP_log("[EPD] PASS: image shown, refresh %u ms\r\n",
                       rd(gShm, EPD_MS_REFRESH));
        }
        else
        {
            DebugP_log("[EPD] FAIL: %s, phase: %s\r\n",
                       NAME(ERROR_NAME, error), NAME(PHASE_NAME, phase));
        }
    }
}

void eink_main(void *args)
{
    int32_t status;

    Drivers_open();
    status = Board_driversOpen();
    DebugP_assert(status == SystemP_SUCCESS);

    DebugP_log("\r\n[EPD] e-paper display with Ethernet upload\r\n");
    CacheP_wbInv(gImage, sizeof(gImage), CacheP_TYPE_ALL);

    display_start();
    status = ethernet_start();
    ClockP_usleep(READY_WAIT_US);
    if (rd(gShm, EPD_MAGIC) != EPD_MAGIC_VALUE)
    {
        DebugP_log("[EPD] FAIL: ICSSG0 PRU0 did not start\r\n");
        status = -1;
    }
    if ((status == 0) && ((rd(gNet, NETM_RX_READY) != NET_MAGIC) ||
                          (rd(gNet, NETM_TX_READY) != NET_MAGIC)))
    {
        DebugP_log("[NET] FAIL: ICSSG1 PRUs did not start\r\n");
        status = -1;
    }
    if (status != 0)
    {
        DebugP_log("[EPD] END\r\n");
        while (1)
        {
            ClockP_sleep(1);
        }
    }

    gUpload.buf[0] = gImage[0];
    gUpload.buf[1] = gImage[1];
    gUpload.got = (const volatile uint8_t *)(gNet + NETM_GOT);
    gUpload.open = open_upload;
    gUpload.sync = sync_image;
    upload_init(&gUpload, now_ms());
    DebugP_log("[EPD] PASS: ready for images\r\n[EPD] END\r\n");

    while (1)
    {
        net_poll();
        display_poll();
        ClockP_usleep(POLL_US);
    }
}

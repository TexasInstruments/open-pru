/*
 * Copyright (C) 2025 Texas Instruments Incorporated
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * PRU-SPI encoder-emulation demo - R5F side (phase 3)
 *
 * Loads PRU1 (slave responder) then PRU0 (master), both persistent — neither
 * halts after a burst. R5F sets SPI config once before loading, then
 * repeatedly: prompts for 5 independent 16-bit command words, writes all 5 +
 * sets cfg_trigger once, polls for PRU0 to clear cfg_trigger after running
 * all 5 transfers back-to-back within one CS-low burst, and prints the 5
 * responses. PRU0 supports all 8 (MODE x bit-order) combinations at runtime;
 * PRU1 is hardcoded to MODE3/MSB/16-bit and always responds with 5 fixed
 * words (0x1111/0x2222/0x3333/0x4444/0x5555) regardless of command content
 * - no decode.
 *
 *
 * PRU0 DMEM0 (ICSS_M1 absolute base 0x48600000):
 *   0x00        cfg_mode         R5F writes PRU_SPI_Mode before loading PRU0
 *   0x04        cfg_bitorder     R5F writes PRU_SPI_BitOrder before loading PRU0
 *   0x10        cfg_trigger      R5F sets to 1 to start; PRU0 clears to 0 when done
 *   0x3C        delay_comp_1     R5F sets delay comp 1 before loading PRU0
 *   0x40        delay_comp_2     R5F sets delay comp 2 before loading PRU0
 *   0x14-0x24   cfg_cmd0..4      5 command words (MODE3/MSB path only)
 *   0x28-0x38   master_rx5_0..4  5 response words (MODE3/MSB path only)
 *
 *
 * PRU1 is hardcoded to MODE3/MSB/16-bit and to 5 fixed responses -
 * it is not part of the configurable driver API.
 */

#include <stdio.h>
#include <stdint.h>
#include <kernel/dpl/DebugP.h>
#include <kernel/dpl/ClockP.h>
#include "ti_drivers_config.h"
#include "ti_drivers_open_close.h"
#include "ti_board_open_close.h"
#include <drivers/pruicss.h>

#include <pru0_load_bin.h>
#include <pru1_load_bin.h>

#define DMEM_CFG_MODE        (0x00U)
#define DMEM_CFG_BITORDER    (0x04U)
#define DMEM_CFG_TRIGGER     (0x10U)
#define DMEM_CFG_DELAY_COMP1 (0x3CU)
#define DMEM_CFG_DELAY_COMP2 (0x40U)

/* 5x16-bit command/response DMEM slots */
#define DMEM_CFG_CMD0       (0x14U)
#define DMEM_CFG_CMD1       (0x18U)
#define DMEM_CFG_CMD2       (0x1CU)
#define DMEM_CFG_CMD3       (0x20U)
#define DMEM_CFG_CMD4       (0x24U)
#define DMEM_MASTER_RX5_0   (0x28U)
#define DMEM_MASTER_RX5_1   (0x2CU)
#define DMEM_MASTER_RX5_2   (0x30U)
#define DMEM_MASTER_RX5_3   (0x34U)
#define DMEM_MASTER_RX5_4   (0x38U)

#define DMEM_SLAVE_RX       (0x00U)

/* Must match PRU1's CMD0-3 constants in main.asm (fixed at build time) */
#define CMD_DATA_ID_0       (0x1U)
#define CMD_DATA_ID_1       (0x2U)
#define CMD_DATA_ID_2       (0x3U)
#define CMD_DATA_ID_3       (0x4U)

#define TRIGGER_POLL_SLEEP_US   (10U)
/* Worst-case burst: 80 bits x (10 overhead + 65535 + 65535) cycles
 * = ~10.5M cycles = ~47 ms at 225 MHz. Use 100 ms so any legitimate burst
 * (any legal delay_comp_1/delay_comp_2) completes before the timeout, while
 * a genuinely stuck PRU is still detected and reloaded on the same order of
 * magnitude (once stuck it stays stuck, so detection latency is not critical).
 */
#define TRIGGER_POLL_TIMEOUT_US (100000U)

typedef enum
{
    PRU_SPI_MODE_0 = 0,
    PRU_SPI_MODE_1,
    PRU_SPI_MODE_2,
    PRU_SPI_MODE_3
} PRU_SPI_Mode;

typedef enum
{
    PRU_SPI_MSB_FIRST = 0,
    PRU_SPI_LSB_FIRST
} PRU_SPI_BitOrder;

typedef struct
{
    PRU_SPI_Mode     mode;
    PRU_SPI_BitOrder bitOrder;
    uint32_t delay_comp_1;
    uint32_t delay_comp_2;
} PRU_SPI_Config;

static PRUICSS_Handle gPruHandle;
static uint32_t pru_dmem0 = 0U;
static uint32_t pru_dmem1 = 0U;

static inline void dmem_write32(uint32_t base, uint32_t offset, uint32_t value)
{
    volatile uint32_t *p = (volatile uint32_t *)(base + offset);
    *p = value;
}

static inline uint32_t dmem_read32(uint32_t base, uint32_t offset)
{
    volatile uint32_t *p = (volatile uint32_t *)(base + offset);
    return *p;
}

/* Valid delay-compensation range per the PRU firmware (main.asm:113-121):
 * delay_comp_1/delay_comp_2 are full registers, valid 1-65535. A value of 0
 * defeats the N-1 hardware-loop compensation and can wrap the hardware loop
 * counter; values above 65535 exceed the .loop immediate limit. */
#define DELAY_COMP_MIN (1U)
#define DELAY_COMP_MAX (0xFFFFU)

/* Must be called BEFORE PRUICSS_loadFirmware(PRU0) - loadFirmware resets and
 * starts the core immediately, so config has to already be in DMEM0.
 * Returns 0 on success, -1 if a delay-comp value is out of range. */
static int PRU_SPI_setConfig(const PRU_SPI_Config *cfg)
{
    if (cfg->delay_comp_1 < DELAY_COMP_MIN || cfg->delay_comp_1 > DELAY_COMP_MAX)
    {
        DebugP_log("ERROR: delay_comp_1 %u out of range (1-65535)\r\n",
                   cfg->delay_comp_1);
        DebugP_assert(0);
        return -1;
    }
    if (cfg->delay_comp_2 < DELAY_COMP_MIN || cfg->delay_comp_2 > DELAY_COMP_MAX)
    {
        DebugP_log("ERROR: delay_comp_2 %u out of range (1-65535)\r\n",
                   cfg->delay_comp_2);
        DebugP_assert(0);
        return -1;
    }

    dmem_write32(pru_dmem0, DMEM_CFG_MODE,     (uint32_t)cfg->mode);
    dmem_write32(pru_dmem0, DMEM_CFG_BITORDER, (uint32_t)cfg->bitOrder);
    dmem_write32(pru_dmem0, DMEM_CFG_DELAY_COMP1, cfg->delay_comp_1);
    dmem_write32(pru_dmem0, DMEM_CFG_DELAY_COMP2, cfg->delay_comp_2);
    return 0;
}


/* Writes 5 independent 16-bit command words, sets cfg_trigger once, polls
 * until PRU0 clears it after running all 5 transfers back-to-back, then reads
 * 5 independent response words. Works for any runtime mode/bit-order PRU0 is
 * configured for. commandWords/responsesOut must each point to 5 uint32_t.
 * Returns 1 on success, 0 on timeout. */
static int PRU_SPI_runTransaction5(const uint32_t *commandWords, uint32_t *responsesOut)
{
    dmem_write32(pru_dmem0, DMEM_CFG_CMD0, commandWords[0]);
    dmem_write32(pru_dmem0, DMEM_CFG_CMD1, commandWords[1]);
    dmem_write32(pru_dmem0, DMEM_CFG_CMD2, commandWords[2]);
    dmem_write32(pru_dmem0, DMEM_CFG_CMD3, commandWords[3]);
    dmem_write32(pru_dmem0, DMEM_CFG_CMD4, commandWords[4]);
    dmem_write32(pru_dmem0, DMEM_CFG_TRIGGER, 1U);

    uint32_t elapsed = 0U;
    while (dmem_read32(pru_dmem0, DMEM_CFG_TRIGGER) != 0U)
    {
        ClockP_usleep(TRIGGER_POLL_SLEEP_US);
        elapsed += TRIGGER_POLL_SLEEP_US;
        if (elapsed >= TRIGGER_POLL_TIMEOUT_US)
        {
            /* Clear the trigger if PRU has not cleared it after timeout */
            dmem_write32(pru_dmem0, DMEM_CFG_TRIGGER, 0U);
            return 0;
        }
    }

    responsesOut[0] = dmem_read32(pru_dmem0, DMEM_MASTER_RX5_0);
    responsesOut[1] = dmem_read32(pru_dmem0, DMEM_MASTER_RX5_1);
    responsesOut[2] = dmem_read32(pru_dmem0, DMEM_MASTER_RX5_2);
    responsesOut[3] = dmem_read32(pru_dmem0, DMEM_MASTER_RX5_3);
    responsesOut[4] = dmem_read32(pru_dmem0, DMEM_MASTER_RX5_4);
    return 1;
}

void empty_example_main(void *args)
{
    int32_t  status;
    int32_t  scanf_status;
    uint32_t input = 0U;

    Drivers_open();
    status = Board_driversOpen();
    DebugP_assert(SystemP_SUCCESS == status);

    gPruHandle = PRUICSS_open(CONFIG_PRU_ICSS0);
    DebugP_assert(gPruHandle != NULL);

    const PRUICSS_HwAttrs *pruAttrs = PRUICSS_getAttrs(CONFIG_PRU_ICSS0);
    DebugP_assert(pruAttrs != NULL);
    pru_dmem0 = pruAttrs->pru0DramBase;
    pru_dmem1 = pruAttrs->pru1DramBase;

    status = PRUICSS_initMemory(gPruHandle, PRUICSS_DATARAM(PRUICSS_PRU0));
    DebugP_assert(status != 0);
    status = PRUICSS_initMemory(gPruHandle, PRUICSS_DATARAM(PRUICSS_PRU1));
    DebugP_assert(status != 0);

    /* PRU1 (slave responder) is hardcoded to MODE3/MSB - match it here.
     * Must be written before PRU0 loads. Trigger starts cleared. */
    
    /* Declare the configurations */
    PRU_SPI_Config cfg = { .mode = PRU_SPI_MODE_3, .bitOrder = PRU_SPI_MSB_FIRST, .delay_comp_1 = 8, .delay_comp_2 = 27 };
    /* For this example, SCLK ~ (225Mhz/ (10+d1+d2)) =  225/45 = 5Mhz, change the delay_comp_1 and delay_comp_2 values above according to use case */

    /* Set the configurations. Reject out-of-range delay compensation before
     * loading the PRUs - loadFirmware starts the core immediately. */
    status = PRU_SPI_setConfig(&cfg);
    DebugP_assert(SystemP_SUCCESS == status);
    dmem_write32(pru_dmem0, DMEM_CFG_TRIGGER, 0U);

    status = PRUICSS_loadFirmware(gPruHandle, PRUICSS_PRU1,
                                  PRU1Firmware_0, sizeof(PRU1Firmware_0));
    DebugP_assert(SystemP_SUCCESS == status);
    DebugP_log("[PRU-SPI] PRU1 slave responder loaded\r\n");
    status = PRUICSS_loadFirmware(gPruHandle, PRUICSS_PRU0,
                                  PRU0Firmware_0, sizeof(PRU0Firmware_0));
    DebugP_assert(SystemP_SUCCESS == status);
    DebugP_log("[PRU-SPI] PRU0 master loaded (persistent, never halts)\r\n");

    DebugP_log("Enter 5 16-bit command words per round; PRU1 always responds\r\n");
    DebugP_log("with 0x1111, 0x2222, 0x3333, 0x4444, 0x5555 (in order).\r\n");
    while (1)
    {
        uint32_t commandWords[5];
        uint32_t responses[5];
        uint32_t i;

        DebugP_log("\r\nEnter 5 16-bit command words, one at a time:\r\n");
        i = 0U;
        while (i < 5U)
        {
            DebugP_log("  cmd[%u]: ", i);
            input = 0xFFFFFFFFU;
            scanf_status = DebugP_scanf("%x", &input);
            if (scanf_status != SystemP_SUCCESS) {
                DebugP_log("Invalid input (scan failed).\r\n");
                input = 0U;
                continue;
            }

            if (input > 0xFFFFU)
            {
                DebugP_log("Invalid input, must fit in 16 bits (0x0000-0xFFFF hex).\r\n");
                continue;
            }

            commandWords[i] = input;
            i++;
        }

        if (!PRU_SPI_runTransaction5(commandWords, responses))
        {
            DebugP_log("ERROR: PRU0 timeout waiting for trigger clear. Reloading PRUs...\r\n");
            dmem_write32(pru_dmem0, DMEM_CFG_TRIGGER, 0U);
            status = PRUICSS_loadFirmware(gPruHandle, PRUICSS_PRU1,
                                  PRU1Firmware_0, sizeof(PRU1Firmware_0));
            DebugP_assert(SystemP_SUCCESS == status);
            status = PRUICSS_loadFirmware(gPruHandle, PRUICSS_PRU0,
                                  PRU0Firmware_0, sizeof(PRU0Firmware_0));
            DebugP_assert(SystemP_SUCCESS == status);
            status = PRU_SPI_setConfig(&cfg);
            DebugP_assert(SystemP_SUCCESS == status);
            dmem_write32(pru_dmem0, DMEM_CFG_TRIGGER, 0U);
            continue;
        }

        for (i = 0U; i < 5U; i++)
        {
            DebugP_log("[PRU-SPI] sent cmd[%u]=0x%04X  response[%u]=0x%04X\r\n",
                       i, commandWords[i], i, responses[i]);
        }
    }

    PRUICSS_disableCore(gPruHandle, PRUICSS_PRU0);
    PRUICSS_disableCore(gPruHandle, PRUICSS_PRU1);

    Board_driversClose();
    Drivers_close();
}

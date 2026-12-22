/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - http://www.ti.com/
 */

#include <stdio.h>
#include <string.h>
#include <kernel/dpl/DebugP.h>
#include "ti_drivers_config.h"
#include "ti_drivers_open_close.h"
#include "ti_board_open_close.h"
#include <drivers/pruicss.h>

#include <pru0_load_bin.h>
#include <pru1_load_bin.h>
#if defined(SOC_AM64X) || defined(SOC_AM243X)
#include <board/ioexp/ioexp_tca6424.h>
#endif

/*
 *  This is an example project to show R5F
 *  loading PRU firmware.
 */

/** \brief Global Structure pointer holding PRUSS1 memory Map. */

PRUICSS_Handle gPruIcss0Handle;

#if defined(SOC_AM64X) || defined(SOC_AM243X)

static TCA6424_Config gTCA6424_Config;

static void i2c_io_expander(void *args)
{
    int32_t             status = SystemP_SUCCESS;
    TCA6424_Params      tca6424Params;
    TCA6424_Params_init(&tca6424Params);
    status = TCA6424_open(&gTCA6424_Config, &tca6424Params);
    uint32_t            ioIndex;

    if(status == SystemP_SUCCESS)
    {
        /* set P12 high which controls CPSW_FET_SEL -> enable PRU1 and PRU0 GPIOs */
        ioIndex = 0x0a;
        status = TCA6424_setOutput(
                     &gTCA6424_Config,
                     ioIndex,
                     TCA6424_OUT_STATE_HIGH);

        /* Configure as output  */
        status += TCA6424_config(
                      &gTCA6424_Config,
                      ioIndex,
                      TCA6424_MODE_OUTPUT);
    }
    TCA6424_close(&gTCA6424_Config);
    DebugP_assert(status == SystemP_SUCCESS);
}

#endif

/* Start of each core's data RAM partition, from source/linker_cmd/c_code (PRU0 and PRU1 start at 0). */
#define C_DRAM_OFFSET_PRU       (0x0000U)
#define C_DRAM_OFFSET_RTU_PRU   (0x1000U)
#define C_DRAM_OFFSET_TX_PRU    (0x1800U)

/* Copy a byte array to PRU memory one 32-bit word at a time. PRUICSS_writeMemory() reads its source as
 * uint32_t and rounds the length up to whole words, but the generated data array is a plain uint8_t
 * array: it may not be 4-byte aligned, and its length may not be a multiple of 4. A word is built with
 * memcpy and the last one is zero padded, so nothing outside the array is read. Returns SystemP_SUCCESS
 * only if every word was written. */
static int32_t write_bytes(PRUICSS_Handle h, uint32_t mem, uint32_t byteOffset, const uint8_t *src, uint32_t len)
{
    uint32_t i;
    uint32_t word;
    uint32_t n;

    for (i = 0U; i < len; i += 4U)
    {
        n = ((len - i) < 4U) ? (len - i) : 4U;
        word = 0U;
        memcpy(&word, &src[i], n);
        if (PRUICSS_writeMemory(h, mem, byteOffset + i, &word, 4U) != 1U)
        {
            return SystemP_FAILURE;
        }
    }
    return SystemP_SUCCESS;
}

/* Load one PRU, RTU_PRU or TX_PRU core as the SDK 12.02 "Programmatically Loading PRU C Applications
 * from R5F Core" guide, step 3, describes.
 *
 * Inputs: the core number, the core's IRAM macro, the start of its data RAM partition, the code array
 * and the data array with their sizes in bytes. The memory macros take the slice (0 or 1), not the
 * core number, for RTU_PRU and TX_PRU.
 *
 * Pseudocode:
 *   disable the core
 *   reset the core
 *   write the code to the start of the core's IRAM
 *   write the data to the core's data RAM at the partition start
 *   reset the core again
 *   enable the core
 *   if any step fails, return a failure at once and leave the core disabled
 *   return success
 */
static int32_t load_c_core(PRUICSS_Handle h, uint8_t core, uint32_t iramMem, uint32_t dramOffset,
                           const uint32_t *code, uint32_t codeLen, const uint8_t *data, uint32_t dataLen)
{
    int32_t status;

    status = PRUICSS_disableCore(h, core);
    if (status == SystemP_SUCCESS)
    {
        status = PRUICSS_resetCore(h, core);
    }
    if (status == SystemP_SUCCESS)
    {
        /* codeLen is a multiple of 4 (hexpru writes 32-bit instructions); a short write returns fewer words */
        if (PRUICSS_writeMemory(h, iramMem, 0x00000000U, code, codeLen) != ((codeLen + 3U) / 4U))
        {
            status = SystemP_FAILURE;
        }
    }
    if (status == SystemP_SUCCESS)
    {
        status = write_bytes(h, PRUICSS_DATARAM(core & 1U), dramOffset, data, dataLen);
    }
    if (status == SystemP_SUCCESS)
    {
        status = PRUICSS_resetCore(h, core);
    }
    if (status == SystemP_SUCCESS)
    {
        status = PRUICSS_enableCore(h, core);
    }
    return status;
}

void gpio_toggle_c_main(void *args)
{

    Drivers_open(); // check return status

    int status;
    status = Board_driversOpen();
    DebugP_assert(SystemP_SUCCESS == status);

    gPruIcss0Handle = PRUICSS_open(CONFIG_PRU_ICSS0);

    #if defined(SOC_AM64X) || defined(SOC_AM243X)
    /* Configure the IO Expander to connect the PRU IOs */
    i2c_io_expander(NULL);
    #endif

    status = PRUICSS_initMemory(gPruIcss0Handle, PRUICSS_DATARAM(PRUICSS_PRU0));
    DebugP_assert(status != 0);

    status = PRUICSS_initMemory(gPruIcss0Handle, PRUICSS_DATARAM(PRUICSS_PRU1));
    DebugP_assert(status != 0);

    status = load_c_core(gPruIcss0Handle, PRUICSS_PRU0, PRUICSS_IRAM_PRU(0), C_DRAM_OFFSET_PRU,
        PRU0Firmware_0, sizeof(PRU0Firmware_0), PRU0Firmware_1, sizeof(PRU0Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);
    status = load_c_core(gPruIcss0Handle, PRUICSS_PRU1, PRUICSS_IRAM_PRU(1), C_DRAM_OFFSET_PRU,
        PRU1Firmware_0, sizeof(PRU1Firmware_0), PRU1Firmware_1, sizeof(PRU1Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);

    while (1)
    {
        ClockP_usleep(1);
    }

    Board_driversClose();
    Drivers_close();
}

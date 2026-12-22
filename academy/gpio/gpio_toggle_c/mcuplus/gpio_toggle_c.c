/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - http://www.ti.com/
 */

#include <stdio.h>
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

/* SDK 12.02 "Programmatically Loading PRU C Applications from R5F Core", step 3:
 * disable, reset, write the code to IRAM and the data to data RAM, reset, enable.
 * dramOffset is the core's data RAM partition start from source/linker_cmd/c_code
 * (0 for PRU0/PRU1, 0x1000 for RTU_PRU, 0x1800 for TX_PRU), and the memory macros
 * take the slice (0 or 1), not the core number, for RTU_PRU and TX_PRU. */
static int32_t load_c_core(PRUICSS_Handle h, uint8_t core, uint32_t iramMem, uint32_t dramOffset,
                           const uint32_t *code, uint32_t codeLen, const uint8_t *data, uint32_t dataLen)
{
    PRUICSS_disableCore(h, core);
    PRUICSS_resetCore(h, core);
    PRUICSS_writeMemory(h, iramMem, 0x00000000, (uint32_t *)code, codeLen);
    PRUICSS_writeMemory(h, PRUICSS_DATARAM(core & 1U), dramOffset, (uint32_t *)data, dataLen);
    PRUICSS_resetCore(h, core);
    return PRUICSS_enableCore(h, core);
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

    status = load_c_core(gPruIcss0Handle, PRUICSS_PRU0, PRUICSS_IRAM_PRU(0), 0U,
                              PRU0Firmware_0, sizeof(PRU0Firmware_0), PRU0Firmware_1, sizeof(PRU0Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);
    status = load_c_core(gPruIcss0Handle, PRUICSS_PRU1, PRUICSS_IRAM_PRU(1), 0U,
                              PRU1Firmware_0, sizeof(PRU1Firmware_0), PRU1Firmware_1, sizeof(PRU1Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);

    while (1)
    {
        ClockP_usleep(1);
    }

    Board_driversClose();
    Drivers_close();
}

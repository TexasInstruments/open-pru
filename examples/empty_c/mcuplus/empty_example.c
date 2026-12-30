/*
 *  Copyright (C) 2024-2025 Texas Instruments Incorporated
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
#include <rtupru0_load_bin.h>
#include <rtupru1_load_bin.h>
#include <txpru0_load_bin.h>
#include <txpru1_load_bin.h>
#endif



/*
 *  This is an example project to show R5F
 *  loading PRU firmware.
 */

/** \brief Global Structure pointer holding PRUSS1 memory Map. */

PRUICSS_Handle gPruIcss0Handle;


/* Start of each core's data RAM partition, from source/linker_cmd/c_code (PRU0 and PRU1 start at 0). */
#define C_DRAM_OFFSET_PRU       (0x0000U)
#define C_DRAM_OFFSET_RTU_PRU   (0x1000U)
#define C_DRAM_OFFSET_TX_PRU    (0x1800U)

/**
 * \brief   Copy a byte array to PRU memory one 32-bit word at a time.
 *          PRUICSS_writeMemory() reads its source as uint32_t and rounds the
 *          length up to whole words, but the generated data array is a plain
 *          uint8_t array: it may not be 4-byte aligned, and its length may not
 *          be a multiple of 4. Each word is built with memcpy and the last one
 *          is zero padded, so nothing outside the array is read.
 *
 *          Pseudocode:
 *            for each 4 bytes of the array, starting at its first byte
 *              take the bytes that are left, at most 4
 *              copy them into a word that starts as zero
 *              write the word to PRU memory at the same offset
 *              if the write fails, return a failure at once
 *            return success
 *
 * \param   h           PRUICSS driver handle
 * \param   mem         PRUICSS memory to write, for example PRUICSS_DATARAM(0)
 * \param   byteOffset  Byte offset in that memory where the array goes
 * \param   src         Byte array to copy
 * \param   len         Length of the array in bytes
 *
 * \return  #SystemP_SUCCESS if every word was written, #SystemP_FAILURE otherwise
 */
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

/**
 * \brief   Load one PRU, RTU_PRU or TX_PRU core as the SDK 12.02 "Programmatically
 *          Loading PRU C Applications from R5F Core" guide, step 3, describes.
 *
 *          Pseudocode:
 *            disable the core
 *            reset the core
 *            write the code to the start of the core's IRAM
 *            write the data to the core's data RAM at the partition start
 *            reset the core again
 *            enable the core
 *            if any step fails, return a failure at once and leave the core disabled
 *            return success
 *
 * \param   h           PRUICSS driver handle
 * \param   core        Core number, for example PRUICSS_PRU0 or PRUICSS_RTU_PRU1
 * \param   iramMem     The core's IRAM memory macro. For RTU_PRU and TX_PRU the
 *                      macro takes the slice (0 or 1), not the core number
 * \param   dramOffset  Start of the core's data RAM partition (C_DRAM_OFFSET_*)
 * \param   code        Code array generated by hexpru (<prefix>_0)
 * \param   codeLen     Size of the code array in bytes
 * \param   data        Data array generated by hexpru (<prefix>_1)
 * \param   dataLen     Size of the data array in bytes
 *
 * \return  #SystemP_SUCCESS if the core was loaded and enabled, #SystemP_FAILURE otherwise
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

void empty_example_main(void *args)
{
     Drivers_open(); // check return status

     int status;
     status = Board_driversOpen();
     DebugP_assert(SystemP_SUCCESS == status);

     gPruIcss0Handle = PRUICSS_open(CONFIG_PRU_ICSS0);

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

     #if defined(SOC_AM64X) || defined(SOC_AM243X)
    status = load_c_core(gPruIcss0Handle, PRUICSS_RTU_PRU0, PRUICSS_IRAM_RTU_PRU(0), C_DRAM_OFFSET_RTU_PRU,
        RTUPRU0Firmware_0, sizeof(RTUPRU0Firmware_0), RTUPRU0Firmware_1, sizeof(RTUPRU0Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);
    status = load_c_core(gPruIcss0Handle, PRUICSS_RTU_PRU1, PRUICSS_IRAM_RTU_PRU(1), C_DRAM_OFFSET_RTU_PRU,
        RTUPRU1Firmware_0, sizeof(RTUPRU1Firmware_0), RTUPRU1Firmware_1, sizeof(RTUPRU1Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);
    status = load_c_core(gPruIcss0Handle, PRUICSS_TX_PRU0, PRUICSS_IRAM_TX_PRU(0), C_DRAM_OFFSET_TX_PRU,
        TXPRU0Firmware_0, sizeof(TXPRU0Firmware_0), TXPRU0Firmware_1, sizeof(TXPRU0Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);
    status = load_c_core(gPruIcss0Handle, PRUICSS_TX_PRU1, PRUICSS_IRAM_TX_PRU(1), C_DRAM_OFFSET_TX_PRU,
        TXPRU1Firmware_0, sizeof(TXPRU1Firmware_0), TXPRU1Firmware_1, sizeof(TXPRU1Firmware_1));
    DebugP_assert(SystemP_SUCCESS == status);
     #endif

     while (1)
     {
        ClockP_usleep(1);
     }

     Board_driversClose();
     Drivers_close();
}

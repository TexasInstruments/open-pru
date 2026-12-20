/*
 *  Copyright (C) 2023 Texas Instruments Incorporated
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
#include <stdint.h>
#include <inttypes.h>
#include <kernel/dpl/DebugP.h>
#include <kernel/dpl/ClockP.h>
#include "ti_drivers_config.h"
#include "ti_drivers_open_close.h"
#include "ti_board_open_close.h"
#include <drivers/pruicss.h>

#include <pru0_load_bin.h>

/*
 *  PRU Read Latency Benchmark Application
 *
 *  This application triggers PRU read latency benchmarks and collects results.
 *  The PRU firmware measures the cycle count for memory read operations of
 *  various sizes (4, 8, 16, 32, 64 bytes) from different memory regions.
 */

/* Shared RAM layout, commands and config/result structs (shared with PRU fw) */
#include "pru_bench_proto.h"


/* Core the benchmark firmware runs on (used for all core ops and the banner) */
#define BENCH_PRU_CORE      (PRUICSS_PRU0)
#define BENCH_PRU_CORE_NAME "PRU0"

#if defined(SOC_AM64X)
#define BENCH_SOC_NAME      "AM64x"
#elif defined(SOC_AM243X)
#define BENCH_SOC_NAME      "AM243x"
#elif defined(SOC_AM261X)
#define BENCH_SOC_NAME      "AM261x"
#else
#define BENCH_SOC_NAME      "UNKNOWN"
#endif

#if defined(SOC_AM64X) || defined(SOC_AM243X)
#define BENCH_ICSS_NAME     "ICSSG"
#else
#define BENCH_ICSS_NAME     "ICSSM"
#endif

/* Print a clock as MHz plus the period in ns (3 decimals) */
#define BENCH_PERIOD_PS(freqHz)   ((uint32_t)(1000000000000ULL / (freqHz)))

/*******************************************************************************
*  What gets benchmarked: compile time selection (pru_bench_config.h) and the
*  per SoC region table (soc/). Each region is run with every read size below
*  that fits inside it.
******************************************************************************/
#if defined(SOC_AM64X) || defined(SOC_AM243X)
/* Include the SoC resources (GPIO) by default; override with
 * -DPRU_BENCH_INCLUDE_SOC_RESOURCES=0 */
#ifndef PRU_BENCH_INCLUDE_SOC_RESOURCES
#define PRU_BENCH_INCLUDE_SOC_RESOURCES (1)
#endif
#endif
#include "pru_bench_regions.h"

static const uint32_t gReadTypes[] = {
    TEST_TYPE_4BYTE, TEST_TYPE_8BYTE, TEST_TYPE_16BYTE, TEST_TYPE_32BYTE, TEST_TYPE_64BYTE
};
#define NUM_READ_TYPES      ((uint32_t)(sizeof(gReadTypes) / sizeof(gReadTypes[0])))
#define MAX_TESTS           (PRU_BENCH_NUM_REGIONS * NUM_READ_TYPES)

/*******************************************************************************
 *  Global Variables
 ******************************************************************************/

/* PRUICSS Handle */
PRUICSS_Handle gPruIcss0Handle;

/* Results storage */
PruReadTestResult gTestResults[MAX_TESTS];
const PruBenchRegion *gTestRegions[MAX_TESTS]; /* region of each result */
uint32_t gNumResults = 0;

/*******************************************************************************
 *  Helper Functions
 ******************************************************************************/

/**
 * @brief Get byte size for test type
 */
uint32_t getTestByteSize(uint32_t testType)
{
    switch(testType)
    {
        case TEST_TYPE_4BYTE:  return 4;
        case TEST_TYPE_8BYTE:  return 8;
        case TEST_TYPE_16BYTE: return 16;
        case TEST_TYPE_32BYTE: return 32;
        case TEST_TYPE_64BYTE: return 64;
        default:               return 0;
    }
}

/**
 * @brief Check that a read of this type fits the region and is allowed on it
 */
static uint32_t isTestValid(const PruBenchRegion *region, uint32_t testType)
{
    uint32_t bytes = getTestByteSize(testType);

    return (bytes <= region->maxBytes) && ((region->offset + bytes) <= region->size);
}

/**
 * @brief Write test configuration to PRU shared memory
 */
void writeTestConfig(PRUICSS_Handle handle, PruReadTestConfig *config)
{
    uint32_t data;

    /* Write base address */
    data = config->baseAddress;
    PRUICSS_writeMemory(handle, PRUICSS_SHARED_RAM, SMEM_BASE_ADDRESS_OFFSET, &data, 4);

    /* Write offset */
    data = config->offset;
    PRUICSS_writeMemory(handle, PRUICSS_SHARED_RAM, SMEM_BASE_OFFSET_OFFSET, &data, 4);

    /* Write number of iterations */
    data = config->numIterations;
    PRUICSS_writeMemory(handle, PRUICSS_SHARED_RAM, SMEM_NUM_ITERATIONS_OFFSET, &data, 4);
}

/**
 * @brief Trigger test by writing command to START_EVENT
 */
void triggerTest(PRUICSS_Handle handle, uint32_t testType)
{
    PRUICSS_writeMemory(handle, PRUICSS_SHARED_RAM, SMEM_START_EVENT_OFFSET, &testType, 4);
}

/**
 * @brief Poll for test completion (START_EVENT becomes 0)
 */
void waitForTestComplete(PRUICSS_Handle handle)
{
    uint32_t startEvent = 1;
    uint32_t timeout = 10000; /* 10 second timeout */

    while(startEvent != 0 && timeout > 0)
    {
        PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, SMEM_START_EVENT_OFFSET, &startEvent, 4);
        ClockP_usleep(1000); /* 1ms delay */
        timeout--;
    }

    if(timeout == 0)
    {
        DebugP_log("WARNING: Test timeout!\r\n");
    }
}

/**
* @brief Wait for PRU to signal it has completed initialization
*        PRU writes PRU_READY_MAGIC to SMEM_PRU_READY_OFFSET when ready
*/
void waitForPruReady(PRUICSS_Handle handle)
{
uint32_t readyFlag = 0;
uint32_t timeout = 10000; /* 10 second timeout (100us * 10000 = 1s, but we check more) */

while(readyFlag != PRU_READY_MAGIC && timeout > 0)
{
    PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, SMEM_PRU_READY_OFFSET, &readyFlag, 4);
    ClockP_usleep(100); /* 100us polling interval */
    timeout--;
}

if(timeout == 0)
{
    DebugP_log("WARNING: PRU initialization timeout! ready flag = 0x%08" PRIX32 " (expected 0x%08" PRIX32 ")\r\n",
            readyFlag, (uint32_t)PRU_READY_MAGIC);

    /* Dump the start of shared RAM to see whether the PRU wrote anything at all */
    {
        uint32_t dump[12];
        uint32_t w;

        PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, 0U, dump, sizeof(dump));
        for(w = 0; w < 12U; w++)
        {
            DebugP_log("  SMEM[0x%02" PRIX32 "] = 0x%08" PRIX32 "\r\n", w * 4U, dump[w]);
        }
    }

#if defined(SOC_AM64X) || defined(SOC_AM243X)
    /* Is PRU0 running, and did the ready write land in its own data RAM instead? */
    {
        const PRUICSS_HwAttrs *attrs = PRUICSS_getAttrs(CONFIG_PRU_ICSS0);
        uint32_t ctrl = CSL_REG32_RD(attrs->pru0CtrlRegBase + CSL_ICSS_G_PR1_PDSP0_IRAM_CONTROL);
        uint32_t stat = CSL_REG32_RD(attrs->pru0CtrlRegBase + CSL_ICSS_G_PR1_PDSP0_IRAM_STATUS);
        uint32_t dram0Ready = 0;

        PRUICSS_readMemory(handle, PRUICSS_DATARAM(0), SMEM_PRU_READY_OFFSET, &dram0Ready, 4);
        DebugP_log("  PRU0 CONTROL = 0x%08" PRIX32 " STATUS(PC) = 0x%08" PRIX32 "\r\n", ctrl, stat);
        DebugP_log("  PRU0 DRAM0[0x%02" PRIX32 "] = 0x%08" PRIX32 "\r\n",
                (uint32_t)SMEM_PRU_READY_OFFSET, dram0Ready);
    }
#endif
}
}

/**
 * @brief Read results from PRU shared memory
 */
void readTestResults(PRUICSS_Handle handle, PruReadTestResult *result, PruReadTestConfig *config)
{
    /* Store test config info in result */
    result->testType = config->testType;
    result->baseAddress = config->baseAddress;
    result->numIterations = config->numIterations;

    /* Read results from shared memory */
    PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, SMEM_MIN_CYCLES_OFFSET, &result->minCycles, 4);
    PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, SMEM_MAX_CYCLES_OFFSET, &result->maxCycles, 4);
    PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, SMEM_TOTAL_CYCLES_LOW_OFFSET, &result->totalCyclesLow, 4);
    PRUICSS_readMemory(handle, PRUICSS_SHARED_RAM, SMEM_TOTAL_CYCLES_HIGH_OFFSET, &result->totalCyclesHigh, 4);
}

/**
 * @brief Print results for a single test to UART
 */
void printTestResult(const PruBenchRegion *region, PruReadTestResult *result)
{
    uint64_t totalCycles;
    uint32_t avgCycles;

    /* Calculate average (ignoring high bits if total fits in 32 bits) */
    totalCycles = ((uint64_t)result->totalCyclesHigh << 32) | result->totalCyclesLow;
    avgCycles = (uint32_t)(totalCycles / result->numIterations);

    DebugP_log("Memory: %s (0x%08" PRIX32 ") | Test: %" PRIu32 "-byte read\r\n",
            region->name,
            result->baseAddress,
            getTestByteSize(result->testType));
    DebugP_log("  Iterations: %" PRIu32 "\r\n", result->numIterations);
    DebugP_log("  Min cycles: %" PRIu32 "\r\n", result->minCycles);
    DebugP_log("  Max cycles: %" PRIu32 "\r\n", result->maxCycles);
    DebugP_log("  Avg cycles: %" PRIu32 "\r\n", avgCycles);
    DebugP_log("----------------------------------------\r\n");
}

/**
 * @brief Print summary of all results
 */
void printResultsSummary(void)
{
    uint32_t i;

    DebugP_log("\r\n");
    DebugP_log("============================= SUMMARY =============================\r\n");
    DebugP_log("%-18s %-6s %8s %8s %8s\r\n", "Region", "Bytes", "Min", "Max", "Avg");
    DebugP_log("---------------------------------------------------------------\r\n");

    for(i = 0; i < gNumResults; i++)
    {
        uint64_t totalCycles = ((uint64_t)gTestResults[i].totalCyclesHigh << 32) | gTestResults[i].totalCyclesLow;
        uint32_t avgCycles = (uint32_t)(totalCycles / gTestResults[i].numIterations);

        DebugP_log("%-18s %6" PRIu32 " %8" PRIu32 " %8" PRIu32 " %8" PRIu32 "\r\n",
                gTestRegions[i]->name,
                getTestByteSize(gTestResults[i].testType),
                gTestResults[i].minCycles,
                gTestResults[i].maxCycles,
                avgCycles);
    }
    DebugP_log("===================================================================\r\n");
}

/*******************************************************************************
 *  Main Function
 ******************************************************************************/
void read_latency_example_main(void *args)
{
    int32_t status;
    uint32_t r;
    uint32_t t;

    Drivers_open();

    status = Board_driversOpen();
    DebugP_assert(SystemP_SUCCESS == status);

    DebugP_log("\r\n");
    DebugP_log("========================================\r\n");
    DebugP_log("PRU Read Latency Benchmark\r\n");
    DebugP_log("========================================\r\n");

    /* Open PRUICSS */
    gPruIcss0Handle = PRUICSS_open(CONFIG_PRU_ICSS0);
    DebugP_assert(gPruIcss0Handle != NULL);

    /* Tell the user exactly what is being benchmarked */
    {
        const PRUICSS_HwAttrs *attrs = PRUICSS_getAttrs(CONFIG_PRU_ICSS0);
        DebugP_assert(attrs != NULL);
        uint32_t corePs = BENCH_PERIOD_PS(CONFIG_PRU_ICSS0_CORE_CLK_FREQ_HZ);
        uint32_t iepPs  = BENCH_PERIOD_PS(CONFIG_PRU_ICSS0_IEP_CLK_FREQ_HZ);

        DebugP_log("SoC    : %s\r\n", BENCH_SOC_NAME);
        DebugP_log("Target : %s%" PRIu32 " (base 0x%08" PRIX32 ")\r\n",
                BENCH_ICSS_NAME, (uint32_t)attrs->instance, (uint32_t)attrs->baseAddr);
        DebugP_log("Core   : %s\r\n", BENCH_PRU_CORE_NAME);
        DebugP_log("Core clk (syscfg): %" PRIu32 " Hz, 1 cycle = %" PRIu32 ".%03" PRIu32 " ns\r\n",
                (uint32_t)CONFIG_PRU_ICSS0_CORE_CLK_FREQ_HZ,
                (uint32_t)(corePs / 1000U), (uint32_t)(corePs % 1000U));
        DebugP_log("IEP  clk (syscfg): %" PRIu32 " Hz, 1 cycle = %" PRIu32 ".%03" PRIu32 " ns\r\n",
                (uint32_t)CONFIG_PRU_ICSS0_IEP_CLK_FREQ_HZ,
                (uint32_t)(iepPs / 1000U), (uint32_t)(iepPs % 1000U));
#if defined(SOC_AM64X) || defined(SOC_AM243X)
        /* Live register state, not just what syscfg asked for */
        {
            uint32_t coreSync = CSL_REG32_RD(attrs->cfgRegBase + CSL_ICSSCFG_CORE_SYNC_REG) &
                                CSL_ICSSCFG_CORE_SYNC_REG_CORE_VBUSP_SYNC_EN_MASK;
            uint32_t iepSync  = CSL_REG32_RD(attrs->cfgRegBase + CSL_ICSSCFG_IEPCLK) &
                                CSL_ICSSCFG_IEPCLK_OCP_EN_MASK;

            DebugP_log("CORE_SYNC_REG.CORE_VBUSP_SYNC_EN = %" PRIu32 " (%s)\r\n", coreSync,
                    coreSync ? "sync: core clk = ICLK" : "async: core clk = CORE_CLK");
            DebugP_log("IEPCLK.OCP_EN                    = %" PRIu32 " (%s)\r\n", iepSync,
                    iepSync ? "sync: IEP clk = core clk" : "async: IEP clk = IEP source");
        }
#endif
        DebugP_log("Targets: %s%s%s, %s, %" PRIu32 " regions, %" PRIu32 " iterations\r\n",
                PRU_BENCH_USE_ICSSG0 ? "ICSSG0" : "",
                (PRU_BENCH_USE_ICSSG0 && PRU_BENCH_USE_ICSSG1) ? " + " : "",
                PRU_BENCH_USE_ICSSG1 ? "ICSSG1" : "",
                PRU_BENCH_INCLUDE_PERIPHERALS ? "memories+peripherals" : "memories only",
                (uint32_t)PRU_BENCH_NUM_REGIONS, (uint32_t)PRU_BENCH_NUM_ITERATIONS);
        DebugP_log("----------------------------------------\r\n");
    }

    /* Initialize PRU memory */
    status = PRUICSS_initMemory(gPruIcss0Handle, PRUICSS_DATARAM(BENCH_PRU_CORE));
    DebugP_assert(status != 0);

    status = PRUICSS_initMemory(gPruIcss0Handle, PRUICSS_SHARED_RAM);
    DebugP_assert(status != 0);

    /* Clear the ready flag BEFORE loading: loadFirmware() starts the core, which
     * writes PRU_READY_MAGIC straight away. Clearing afterwards would erase it. */
    {
        uint32_t zero = 0;
        PRUICSS_writeMemory(gPruIcss0Handle, PRUICSS_SHARED_RAM, SMEM_PRU_READY_OFFSET, &zero, 4);
    }

    /* Load PRU firmware */
    DebugP_log("Loading PRU firmware...\r\n");

    status = PRUICSS_disableCore(gPruIcss0Handle, BENCH_PRU_CORE);
    DebugP_assert(SystemP_SUCCESS == status);

    status = PRUICSS_loadFirmware(gPruIcss0Handle, BENCH_PRU_CORE, PRU0Firmware_0, sizeof(PRU0Firmware_0));
    DebugP_assert(SystemP_SUCCESS == status);

    /* PRUICSS_loadFirmware() already starts each core, so PRU0 is running now */
    DebugP_log("%s core started, waiting for ready...\r\n", BENCH_PRU_CORE_NAME);

    /* Wait for PRU to signal initialization complete */
waitForPruReady(gPruIcss0Handle);

    DebugP_log("Running benchmarks...\r\n");
    DebugP_log("----------------------------------------\r\n");

    /* Run every valid (region, read size) pair from the region table */
    gNumResults = 0;
    for(r = 0; r < PRU_BENCH_NUM_REGIONS; r++)
    {
        const PruBenchRegion *region = &gPruBenchRegions[r];

        for(t = 0; t < NUM_READ_TYPES; t++)
        {
            PruReadTestConfig config;

            if(!isTestValid(region, gReadTypes[t]))
            {
                continue;
            }

            config.baseAddress   = region->base;
            config.offset        = region->offset;
            config.numIterations = PRU_BENCH_NUM_ITERATIONS;
            config.testType      = gReadTypes[t];

            DebugP_log("Test %" PRIu32 ": %s %" PRIu32 "-byte read\r\n",
                    gNumResults + 1U, region->name, getTestByteSize(config.testType));

            writeTestConfig(gPruIcss0Handle, &config);
            triggerTest(gPruIcss0Handle, config.testType);
            waitForTestComplete(gPruIcss0Handle);

            readTestResults(gPruIcss0Handle, &gTestResults[gNumResults], &config);
            gTestRegions[gNumResults] = region;
            printTestResult(region, &gTestResults[gNumResults]);

            gNumResults++;
        }
    }

    /* Print summary */
    printResultsSummary();

    DebugP_log("\r\nBenchmark complete!\r\n");

    /* Disable PRU */
    PRUICSS_disableCore(gPruIcss0Handle, BENCH_PRU_CORE);

    Board_driversClose();
    Drivers_close();
}
/*
 *  SPDX-License-Identifier: BSD-3-Clause
 *  Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 */
/*
 *  PRU edge capture, R5F host for the LP-AM243.
 *  PRU0 of ICSSG0 (gen.asm) drives pulses of known width on R30 bit 16 (pad
 *  PRG0_PRU0_GPO16). RTU_PRU0 (cap.asm) reads R31 bit 16 and logs every edge with
 *  a cycle stamp into shared RAM. The host loads both, then checks the logged
 *  widths and periods against the generator's cycle model and prints EDGECAP
 *  lines. One control run (generator not started) comes first, then the
 *  measured runs.
 *
 *  The pad (PRG0_PRU0_GPO16, mux mode 0, input buffer on, no pull) is set in
 *  example.syscfg. The input buffer on is what lets R31 bit 16 read back the
 *  level PRU0 drives on the same pad.
 *
 *  While a capture runs, the host does not touch PRU shared RAM: it sleeps for
 *  the generator's run time and reads the results afterwards. The capture's
 *  cycle stamp is a software count (cap.asm), so a store to shared RAM that
 *  has to wait for an R5F access loses those cycles from the stamp.
 */
#include <stdio.h>
#include <string.h>
#include <kernel/dpl/DebugP.h>
#include <kernel/dpl/ClockP.h>
#include <drivers/pruicss.h>
#include "ti_drivers_config.h"
#include "ti_drivers_open_close.h"
#include "ti_board_open_close.h"
#include <pru0_load_bin.h>
#include <rtupru0_load_bin.h>

#define SH        ((volatile uint32_t *)0x30010000u)    /* PRU shared RAM: generator table */
#define EV        ((volatile uint32_t *)0x30018000u)    /* PRU shared RAM: event log */
#define NEV       4096u
#define GAP       500u
#define NROWS     10u
static const uint32_t rown[NROWS] = {1, 2, 3, 4, 9, 24, 49, 99, 499, 4999};
#define REPS      100u
#define PRU_MHZ   200u

/* How the host waits for the end of a capture.
 * 0: sleeps through it (the default; no R5F access to shared RAM during the capture)
 * 1: reads the done flag every 10 us
 * 2: reads the done flag back to back
 * 3: lab check only, modes 0, 1 and 2 in turn */
#ifndef EDGECAP_WAIT
#define EDGECAP_WAIT 0
#endif
#ifndef EDGECAP_RUNS
#define EDGECAP_RUNS 3
#endif

static PRUICSS_Handle gPru;

/* Generator run time in microseconds from the cycle model in gen.asm, plus 2 ms */
static uint32_t run_us(uint32_t reps)
{
    uint64_t cyc = 0;
    for (uint32_t r = 0; r < NROWS; r++)
    {
        cyc += (uint64_t)reps * (2u * rown[r] + 2u * GAP + 6u);
    }
    return (uint32_t)(cyc / PRU_MHZ) + 2000u;
}

/* Runs one capture; returns the number of events logged */
static uint32_t one_run(const char *tag, uint32_t gen, uint32_t reps, uint32_t wait)
{
    PRUICSS_disableCore(gPru, PRUICSS_PRU0);
    PRUICSS_disableCore(gPru, PRUICSS_RTU_PRU0);
    memset((void *)(uintptr_t)SH, 0, 0x200);
    for (uint32_t i = 0; i < NEV * 2; i++) EV[i] = 0;
    SH[1] = NROWS; SH[3] = GAP;
    for (uint32_t i = 0; i < NROWS; i++) { SH[0x10 / 4 + 2 * i] = rown[i]; SH[0x10 / 4 + 2 * i + 1] = reps; }
    if (gen != 0u)
    {
        PRUICSS_loadFirmware(gPru, PRUICSS_PRU0, PRU0Firmware_0, sizeof(PRU0Firmware_0));
    }
    PRUICSS_loadFirmware(gPru, PRUICSS_RTU_PRU0, RTUPRU0Firmware_0, sizeof(RTUPRU0Firmware_0));
    /* bounded: at most 10 ms for the capture core to report that it polls */
    for (int i = 0; i < 100 && SH[0x100 / 4] != 0x52554E21u; i++) ClockP_usleep(100);
    SH[0] = 1;                                                 /* go flag for the generator */
    if (wait == 0u)
    {
        ClockP_usleep(run_us(reps));
    }
    else
    {
        /* bounded: at most 2,000,000 reads */
        for (uint32_t spins = 0; SH[2] != 0x600D600Du && spins < 2000000u; spins++)
        {
            if (wait == 1u) ClockP_usleep(10);
        }
        ClockP_usleep(2000);
    }
    PRUICSS_disableCore(gPru, PRUICSS_RTU_PRU0);
    PRUICSS_disableCore(gPru, PRUICSS_PRU0);
    uint32_t n = 0;
    while (n < NEV && (EV[2 * n] != 0 || EV[2 * n + 1] != 0)) n++;
    DebugP_log("EDGECAP %s gen_done=%u events=%u\r\n", tag, (unsigned)(SH[2] == 0x600D600Du), (unsigned)n);
    return n;
}

static void analyse(const char *tag, uint32_t n, uint32_t reps)
{
    uint32_t idx = 0, bad = 0, ok_rows = 0, off = 0;
    for (uint32_t r = 0; r < NROWS; r++)
    {
        uint32_t wmin = 0xFFFFFFFFu, wmax = 0, pmin = 0xFFFFFFFFu, pmax = 0, prev_rise = 0, pc = 0, np = 0;
        uint64_t wsum = 0, psum = 0;
        uint32_t expw = 2 * rown[r] + 2, expp = 2 * rown[r] + 2 * GAP + 6;
        for (uint32_t k = 0; k < reps; k++)
        {
            if (idx + 1 >= n) { bad++; break; }
            uint32_t ts_r = EV[2 * idx], lv_r = EV[2 * idx + 1], ts_f = EV[2 * (idx + 1)], lv_f = EV[2 * (idx + 1) + 1];
            if (lv_r != 1 || lv_f != 0) { bad++; idx++; k--; continue; }
            uint32_t w = ts_f - ts_r;
            wsum += w; if (w < wmin) wmin = w; if (w > wmax) wmax = w; np++;
            if ((expw >= 10u) && (w != expw))
            {
                off++;
                DebugP_log("EDGECAP %s off n=%u pulse=%u width=%u exp=%u rise_ts=%u\r\n", tag, (unsigned)rown[r], (unsigned)k,
                           (unsigned)w, (unsigned)expw, (unsigned)ts_r);
            }
            if (pc) { uint32_t p = ts_r - prev_rise; psum += p; if (p < pmin) pmin = p; if (p > pmax) pmax = p; }
            pc++; prev_rise = ts_r; idx += 2;
        }
        DebugP_log("EDGECAP %s row n=%u pulses=%u width_cyc exp=%u min=%u mean_x100=%u max=%u | period_cyc exp=%u min=%u mean_x100=%u max=%u\r\n",
            tag, (unsigned)rown[r], (unsigned)np, (unsigned)expw, (unsigned)wmin, (unsigned)(np ? wsum * 100 / np : 0), (unsigned)wmax,
            (unsigned)expp, (unsigned)pmin, (unsigned)(np > 1 ? psum * 100 / (np - 1) : 0), (unsigned)pmax);
        if (np == reps) ok_rows++;
    }
    DebugP_log("EDGECAP %s summary events=%u rows_complete=%u/%u skipped=%u widths_off=%u\r\n", tag, (unsigned)n, (unsigned)ok_rows,
               (unsigned)NROWS, (unsigned)bad, (unsigned)off);
}

void pru_edgecap_example_main(void *args)
{
    Drivers_open();
    int status = Board_driversOpen();
    DebugP_assert(SystemP_SUCCESS == status);
    gPru = PRUICSS_open(CONFIG_PRU_ICSS0);
    PRUICSS_initMemory(gPru, PRUICSS_DATARAM(PRUICSS_PRU0));
    PRUICSS_initMemory(gPru, PRUICSS_SHARED_RAM);
    DebugP_log("EDGECAP START wait=%u\r\n", (unsigned)EDGECAP_WAIT);
    one_run("ctl_no_generator", 0u, REPS, 0u);
    for (int run = 1; run <= EDGECAP_RUNS; run++)
    {
        char tag[24];
        uint32_t w = (EDGECAP_WAIT == 3) ? (uint32_t)(run % 3) : (uint32_t)EDGECAP_WAIT;
        snprintf(tag, sizeof tag, "run%d_w%u", run, (unsigned)w);
        analyse(tag, one_run(tag, 1u, REPS, w), REPS);
    }
    DebugP_log("EDGECAP END\r\n");
    while (1) ClockP_usleep(1000);
}

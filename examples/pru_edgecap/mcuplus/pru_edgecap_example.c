/*
 *  SPDX-License-Identifier: BSD-3-Clause
 *  Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
 */
/*
 *  File: pru_edgecap_example.c
 *
 *  PRU edge capture, R5F host for the LP-AM243.
 *  PRU0 of ICSSG0 (gen.asm) drives pulses of known width on R30 bit 16 (pad
 *  PRG0_PRU0_GPO16). RTU_PRU0 (cap.asm) reads R31 bit 16 and logs every edge with
 *  a cycle stamp into shared RAM. The host loads both, then checks the logged
 *  widths and periods against the generator's cycle model and prints EDGECAP
 *  lines. One control run (generator not started) comes first, then the
 *  measured runs. Every PRUICSS call is checked; the host stops with an
 *  EDGECAP FAIL line if one fails or if the capture core never reports that
 *  it runs.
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

/* PRU shared RAM, as the R5F sees it (the PRU cores see it at 0x10000) */
#define SH               ((volatile uint32_t *)0x30010000u)   /* generator table and status words */
#define EV               ((volatile uint32_t *)0x30018000u)   /* event log: (stamp, level) pairs */

/* Word indexes into SH. The generator table is gen.asm's, the status words are cap.asm's. */
#define SH_GO            0u                  /* generator: go flag, written 1 here */
#define SH_ROWS          1u                  /* generator: number of rows */
#define SH_DONE          2u                  /* generator: DONE_MAGIC when finished */
#define SH_GAP           3u                  /* generator: low-time loop count g */
#define SH_TABLE         (0x10u / 4u)        /* generator: rows start here, (n, repetitions) each */
#define SH_STATUS        (0x100u / 4u)       /* capture: status words; [0] is RUN_MAGIC while it polls */
#define SH_CLEAR_BYTES   0x200u              /* table plus status words, cleared before every run */

#define RUN_MAGIC        0x52554E21u         /* 'RUN!', written by cap.asm when it starts polling */
#define DONE_MAGIC       0x600D600Du         /* written by gen.asm after the last row */

#define NEV              4096u               /* event slots in the log, 8 bytes each */
/* NROWS, GAP, REPS and n in every row must each be at least 1: gen.asm counts each loop down with sub
 * then qbne, so a 0 wraps to 2^32 passes. */
#define GAP              500u                /* low-time loop count g: low time is 2g + 4 PRU cycles */
#define NROWS            10u
#define REPS             100u                /* pulses per row */
#define PRU_MHZ          200u                /* PRU core clock in MHz: one cycle is 5 ns */

/* Pulse high time is 2n + 2 cycles, period 2n + 2g + 6 cycles (gen.asm). n for each row: */
static const uint32_t rown[NROWS] = {1, 2, 3, 4, 9, 24, 49, 99, 499, 4999};

#define MIN_EXACT_WIDTH  10u                 /* cycles: shorter pulses log as 10 (cap.asm handler plus one poll) */
#define PERIOD_TOL       1u                  /* cycles: the period may be this far from the model */

#define RUN_WAIT_POLLS   100u                /* wait for the capture core's RUN marker: at most */
#define RUN_WAIT_US      100u                /*   100 x 100 us = 10 ms */
#define DONE_MAX_SPINS   2000000u            /* modes 1 and 2: at most this many reads of the done word */
#define DONE_POLL_US     10u                 /* mode 1: pause between reads */
#define SETTLE_US        2000u               /* let the last events reach the log (mode 1 and 2) */
#define RUN_MARGIN_US    2000u               /* mode 0: sleep this much longer than the modelled run time */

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
static uint32_t gProblems;      /* count of runs or checks that did not come out as expected */

static void edgecap_fail(const char *what, int32_t status)
{
    DebugP_log("EDGECAP FAIL %s (status %d)\r\n", what, (int)status);
}

/* Generator run time in microseconds from the cycle model in gen.asm, plus RUN_MARGIN_US */
static uint32_t run_us(uint32_t reps)
{
    uint64_t cyc = 0;
    for (uint32_t r = 0; r < NROWS; r++)
    {
        cyc += (uint64_t)reps * (2u * rown[r] + 2u * GAP + 6u);
    }
    return (uint32_t)(cyc / PRU_MHZ) + RUN_MARGIN_US;
}

/* Stops two cores, in the order given. Both calls are always made. Returns SystemP_SUCCESS only if
 * both succeed, otherwise the first failure. */
static int32_t stop_cores(uint8_t first, uint8_t second)
{
    int32_t status1;
    int32_t status2;

    status1 = PRUICSS_disableCore(gPru, first);
    status2 = PRUICSS_disableCore(gPru, second);
    return (status1 != SystemP_SUCCESS) ? status1 : status2;
}

/* Runs one capture.
 *
 * Inputs: tag for the log lines, gen (start the generator, or leave PRU0 stopped for the
 * control), pulses per row, wait mode. Output: *nev, the number of events logged.
 * Returns SystemP_SUCCESS, or SystemP_FAILURE after an EDGECAP FAIL line.
 *
 * Pseudocode:
 *   stop both cores
 *   clear the table, the status words and the event log
 *   write the row count, the gap and the rows
 *   load the generator (unless this is the control) and the capture core
 *   wait, bounded, until the capture core reports RUN_MAGIC; stop with a failure if it does not
 *   set the go flag after a memory barrier, so the table is visible first
 *   wait for the end of the capture (mode 0 sleeps, modes 1 and 2 read the done word)
 *   stop both cores
 *   count the events: slots from the start until the first empty (0, 0) one
 */
static int32_t one_run(const char *tag, uint32_t gen, uint32_t reps, uint32_t wait, uint32_t *nev)
{
    int32_t status;
    uint32_t n = 0;

    status = stop_cores(PRUICSS_PRU0, PRUICSS_RTU_PRU0);
    if (status != SystemP_SUCCESS)
    {
        edgecap_fail("stopping both cores before the run", status);
        return SystemP_FAILURE;
    }
    /* Zero everything the PRUs read or write: go flag 0 (the generator waits for 1), done 0 (not
     * finished), the capture core's status words 1 to 3 (it writes them only when the log fills,
     * so they stay 0 in a normal run; the host counts events from the log, not from them). */
    for (uint32_t i = 0; i < SH_CLEAR_BYTES / 4u; i++)
    {
        SH[i] = 0u;
    }
    /* A zero pair is an empty slot: a real event always has a non-zero stamp (cap.asm adds 2
     * before the first poll). */
    for (uint32_t i = 0; i < NEV * 2u; i++)
    {
        EV[i] = 0u;
    }
    SH[SH_ROWS] = NROWS;
    SH[SH_GAP] = GAP;
    for (uint32_t i = 0; i < NROWS; i++)
    {
        SH[SH_TABLE + 2u * i] = rown[i];
        SH[SH_TABLE + 2u * i + 1u] = reps;
    }
    if (gen != 0u)
    {
        status = PRUICSS_loadFirmware(gPru, PRUICSS_PRU0, PRU0Firmware_0, sizeof(PRU0Firmware_0));
        if (status != SystemP_SUCCESS)
        {
            edgecap_fail("loading the generator on PRU0", status);
            return SystemP_FAILURE;
        }
    }
    status = PRUICSS_loadFirmware(gPru, PRUICSS_RTU_PRU0, RTUPRU0Firmware_0, sizeof(RTUPRU0Firmware_0));
    if (status != SystemP_SUCCESS)
    {
        edgecap_fail("loading the capture core on RTU_PRU0", status);
        return SystemP_FAILURE;
    }
    /* bounded: at most 10 ms for the capture core to report that it polls */
    for (uint32_t i = 0; i < RUN_WAIT_POLLS && SH[SH_STATUS] != RUN_MAGIC; i++)
    {
        ClockP_usleep(RUN_WAIT_US);
    }
    if (SH[SH_STATUS] != RUN_MAGIC)
    {
        status = stop_cores(PRUICSS_RTU_PRU0, PRUICSS_PRU0);
        if (status != SystemP_SUCCESS)
        {
            edgecap_fail("stopping both cores after the capture core did not start", status);
        }
        edgecap_fail("the capture core on RTU_PRU0 never wrote its RUN marker", SystemP_FAILURE);
        return SystemP_FAILURE;
    }
    __sync_synchronize();                                      /* table writes complete before the go flag */
    SH[SH_GO] = 1u;                                            /* go flag for the generator */
    if (wait == 0u)
    {
        ClockP_usleep(run_us(reps));
    }
    else
    {
        /* bounded: at most DONE_MAX_SPINS reads */
        for (uint32_t spins = 0; SH[SH_DONE] != DONE_MAGIC && spins < DONE_MAX_SPINS; spins++)
        {
            if (wait == 1u)
            {
                ClockP_usleep(DONE_POLL_US);
            }
        }
        ClockP_usleep(SETTLE_US);
    }
    /* The log is read straight after this, so both cores must really be stopped. */
    status = stop_cores(PRUICSS_RTU_PRU0, PRUICSS_PRU0);
    if (status != SystemP_SUCCESS)
    {
        edgecap_fail("stopping both cores at the end of the run", status);
        return SystemP_FAILURE;
    }
    while (n < NEV && (EV[2u * n] != 0u || EV[2u * n + 1u] != 0u))
    {
        n++;
    }
    DebugP_log("EDGECAP %s gen_done=%u events=%u\r\n", tag, (unsigned)(SH[SH_DONE] == DONE_MAGIC), (unsigned)n);
    *nev = n;
    return SystemP_SUCCESS;
}

/* Checks the logged events against the generator's cycle model and prints the result.
 *
 * Inputs: tag for the log lines, number of events n in the log, pulses per row.
 * Returns 1 if every row is complete and no width is off, no period is more than PERIOD_TOL
 * cycles off, nothing was skipped and no event is left over; otherwise 0.
 *
 * Pseudocode:
 *   for each row r, with width 2n+2 and period 2n+2g+6 cycles from the model:
 *     for each of the reps pulses:
 *       take the next rise and fall event; if they are not (level 1, level 0), skip one event
 *       width = fall stamp - rise stamp; count it off if it differs from the model
 *         (only for widths of MIN_EXACT_WIDTH cycles and up)
 *       period = this rise stamp - the previous rise stamp in the row; count it off if it
 *         differs from the model by more than PERIOD_TOL
 *     print min, mean and max width and period for the row
 *   events left after the last row count as leftover
 *   print the summary with the counts
 */
static uint32_t analyse(const char *tag, uint32_t n, uint32_t reps)
{
    uint32_t idx = 0, bad = 0, ok_rows = 0, off = 0, poff = 0;
    for (uint32_t r = 0; r < NROWS; r++)
    {
        uint32_t wmin = 0xFFFFFFFFu, wmax = 0, pmin = 0xFFFFFFFFu, pmax = 0, prev_rise = 0, pc = 0, np = 0;
        uint32_t row_poff = 0;
        uint64_t wsum = 0, psum = 0;
        uint32_t expw = 2 * rown[r] + 2, expp = 2 * rown[r] + 2 * GAP + 6;
        for (uint32_t k = 0; k < reps; k++)
        {
            if (idx + 1 >= n) { bad++; break; }
            uint32_t ts_r = EV[2 * idx], lv_r = EV[2 * idx + 1], ts_f = EV[2 * (idx + 1)], lv_f = EV[2 * (idx + 1) + 1];
            if (lv_r != 1 || lv_f != 0) { bad++; idx++; k--; continue; }
            uint32_t w = ts_f - ts_r;
            wsum += w; if (w < wmin) wmin = w; if (w > wmax) wmax = w; np++;
            if ((expw >= MIN_EXACT_WIDTH) && (w != expw))
            {
                off++;
                DebugP_log("EDGECAP %s off n=%u pulse=%u width=%u exp=%u rise_ts=%u\r\n", tag, (unsigned)rown[r], (unsigned)k,
                           (unsigned)w, (unsigned)expw, (unsigned)ts_r);
            }
            if (pc)
            {
                uint32_t p = ts_r - prev_rise;
                psum += p; if (p < pmin) pmin = p; if (p > pmax) pmax = p;
                if ((p + PERIOD_TOL < expp) || (p > expp + PERIOD_TOL)) { row_poff++; }
            }
            pc++; prev_rise = ts_r; idx += 2;
        }
        DebugP_log("EDGECAP %s row n=%u pulses=%u width_cyc exp=%u min=%u mean_x100=%u max=%u"
                   " | period_cyc exp=%u min=%u mean_x100=%u max=%u off=%u\r\n",
                   tag, (unsigned)rown[r], (unsigned)np, (unsigned)expw, (unsigned)wmin, (unsigned)(np ? wsum * 100 / np : 0),
                   (unsigned)wmax, (unsigned)expp, (unsigned)pmin, (unsigned)(np > 1 ? psum * 100 / (np - 1) : 0),
                   (unsigned)pmax, (unsigned)row_poff);
        poff += row_poff;
        if (np == reps) ok_rows++;
    }
    uint32_t leftover = (n > idx) ? (n - idx) : 0u;
    uint32_t pass = (ok_rows == NROWS) && (bad == 0u) && (off == 0u) && (poff == 0u) && (leftover == 0u);
    DebugP_log("EDGECAP %s summary events=%u rows_complete=%u/%u skipped=%u widths_off=%u periods_off=%u leftover=%u => %s\r\n",
               tag, (unsigned)n, (unsigned)ok_rows, (unsigned)NROWS, (unsigned)bad, (unsigned)off, (unsigned)poff,
               (unsigned)leftover, pass ? "PASS" : "FAIL");
    return pass;
}

/* Runs the control and the measured runs. Returns SystemP_SUCCESS if every step ran, whether or
 * not the checks passed (those are counted in gProblems), or SystemP_FAILURE if a step failed. */
static int32_t run_all(void)
{
    uint32_t n = 0;
    int32_t status;

    gPru = PRUICSS_open(CONFIG_PRU_ICSS0);
    if (gPru == NULL)
    {
        edgecap_fail("PRUICSS_open", SystemP_FAILURE);
        return SystemP_FAILURE;
    }
    if (PRUICSS_initMemory(gPru, PRUICSS_DATARAM(PRUICSS_PRU0)) == 0u)
    {
        edgecap_fail("clearing PRU0 data RAM", SystemP_FAILURE);
        return SystemP_FAILURE;
    }
    if (PRUICSS_initMemory(gPru, PRUICSS_SHARED_RAM) == 0u)
    {
        edgecap_fail("clearing PRU shared RAM", SystemP_FAILURE);
        return SystemP_FAILURE;
    }
    DebugP_log("EDGECAP START wait=%u\r\n", (unsigned)EDGECAP_WAIT);

    /* control: the capture core runs and the generator does not, so the pad is idle: no event */
    status = one_run("ctl_no_generator", 0u, REPS, 0u, &n);
    if (status != SystemP_SUCCESS)
    {
        return status;
    }
    if (n != 0u)
    {
        gProblems++;
        DebugP_log("EDGECAP ctl_no_generator FAIL events=%u, expected 0\r\n", (unsigned)n);
    }

    for (int run = 1; run <= EDGECAP_RUNS; run++)
    {
        char tag[24];
        uint32_t w = (EDGECAP_WAIT == 3) ? (uint32_t)(run % 3) : (uint32_t)EDGECAP_WAIT;
        snprintf(tag, sizeof tag, "run%d_w%u", run, (unsigned)w);
        status = one_run(tag, 1u, REPS, w, &n);
        if (status != SystemP_SUCCESS)
        {
            return status;
        }
        if (!analyse(tag, n, REPS))
        {
            gProblems++;
        }
    }
    return SystemP_SUCCESS;
}

void pru_edgecap_example_main(void *args)
{
    Drivers_open();
    int status = Board_driversOpen();
    DebugP_assert(SystemP_SUCCESS == status);

    if (run_all() == SystemP_SUCCESS)
    {
        DebugP_log("EDGECAP END problems=%u\r\n", (unsigned)gProblems);
    }
    else
    {
        DebugP_log("EDGECAP STOPPED\r\n");
    }
    /* Intentional: the task stays alive after the last line so the console keeps the results. */
    while (1)
    {
        ClockP_usleep(1000);
    }
}

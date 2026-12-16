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

/**
 *  \file   pru_bench_regions.h
 *
 *  \brief  Memory region descriptor used by the read latency benchmark and
 *          the per SoC region tables.
 *
 *          One table per SoC lists every region once (name, base, size, ...).
 *          The names printed in the logs and the tests that are run are both
 *          generated from that table, so adding a region is a one line change.
 *
 *          Keep this header and the soc/ headers free of SDK includes so they
 *          can be reused by a Linux host application.
 */

#ifndef PRU_BENCH_REGIONS_H_
#define PRU_BENCH_REGIONS_H_

#include <stdint.h>
#include "pru_bench_config.h"

typedef struct {
    const char *name;       /* Printed in logs */
    uint32_t    base;       /* Address as seen by the benchmarking PRU */
    uint32_t    size;       /* Region size in bytes */
    uint32_t    offset;     /* Read offset from base used by the tests */
    uint32_t    maxBytes;   /* Largest read size allowed on this region */
} PruBenchRegion;

/* One table entry, for use as the X argument of the region list macros */
#define PB_REGION(n, b, s, o, m)    { (n), (b), (s), (o), (m) },

#if defined(SOC_AM64X) || defined(SOC_AM243X)
#include "soc/pru_regions_am64x_am243x.h"
#else
#error "No PRU benchmark region table for this SoC, add one under soc/"
#endif

#define PRU_BENCH_NUM_REGIONS   ((uint32_t)(sizeof(gPruBenchRegions) / sizeof(gPruBenchRegions[0])))

#endif /* PRU_BENCH_REGIONS_H_ */

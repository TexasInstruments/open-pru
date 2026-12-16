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
 *  \file   pru_bench_proto.h
 *
 *  \brief  Host <-> PRU protocol for the read latency benchmark.
 *
 *          Single source of truth for the shared RAM layout, command codes
 *          and the config/result structures. Included by the R5F host app,
 *          a Linux host app and the PRU firmware (via .cdecls in main.asm),
 *          so it must stay free of SDK/OS includes.
 */

#ifndef PRU_BENCH_PROTO_H_
#define PRU_BENCH_PROTO_H_

#include <stdint.h>

/*******************************************************************************
 *  Shared RAM layout (offsets from the start of PRU shared RAM)
 *  MIN..TOTAL_HIGH must stay contiguous: the firmware stores them with a
 *  single 16 byte sbco.
 ******************************************************************************/
#define SMEM_START_EVENT_OFFSET         (0x00U)
#define SMEM_NOP_REG_VAL_OFFSET         (0x04U)
#define SMEM_LBCO_REG_VAL_OFFSET        (0x08U)
#define SMEM_BASE_ADDRESS_OFFSET        (0x0CU)
#define SMEM_BASE_OFFSET_OFFSET         (0x10U)
#define SMEM_NUM_ITERATIONS_OFFSET      (0x14U)
#define SMEM_MIN_CYCLES_OFFSET          (0x18U)
#define SMEM_MAX_CYCLES_OFFSET          (0x1CU)
#define SMEM_TOTAL_CYCLES_LOW_OFFSET    (0x20U)
#define SMEM_TOTAL_CYCLES_HIGH_OFFSET   (0x24U)
#define SMEM_PRU_READY_OFFSET           (0x28U)

/* Written by the PRU at SMEM_PRU_READY_OFFSET once initialization is done */
#define PRU_READY_MAGIC                 (0xDEADBEEFU)

/*******************************************************************************
 *  Commands (written to SMEM_START_EVENT_OFFSET, cleared by the PRU on done)
 ******************************************************************************/
#define TEST_TYPE_END                   (0U)
#define TEST_TYPE_4BYTE                 (1U)
#define TEST_TYPE_8BYTE                 (2U)
#define TEST_TYPE_16BYTE                (3U)
#define TEST_TYPE_32BYTE                (4U)
#define TEST_TYPE_64BYTE                (5U)

/*******************************************************************************
 *  Host side structures
 ******************************************************************************/
typedef struct {
    uint32_t baseAddress;      /* Base address for memory read */
    uint32_t offset;           /* Offset from base address */
    uint32_t numIterations;    /* Number of read iterations */
    uint32_t testType;         /* TEST_TYPE_xxx, TEST_TYPE_END terminates a list */
} PruReadTestConfig;

typedef struct {
    uint32_t testType;         /* Which test was run */
    uint32_t baseAddress;      /* Memory region tested */
    uint32_t minCycles;        /* Minimum cycles */
    uint32_t maxCycles;        /* Maximum cycles */
    uint32_t totalCyclesLow;   /* Total cycles (low 32-bit) */
    uint32_t totalCyclesHigh;  /* Total cycles (high 32-bit) */
    uint32_t numIterations;    /* How many iterations */
} PruReadTestResult;

#endif /* PRU_BENCH_PROTO_H_ */

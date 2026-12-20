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
 *  \file   pru_regions_am64x_am243x.h
 *
 *  \brief  Read latency benchmark regions for AM64X / AM243X.
 *
 *          The benchmark PRU runs on ICSSG0. Addresses are as that PRU sees
 *          them:
 *            LOC : ICSSG0 local address map (direct, fast path)
 *            SYS : SoC address map, through the OCP master port
 *
 *          What is included is selected in pru_bench_config.h.
 */

#ifndef PRU_REGIONS_AM64X_AM243X_H_
#define PRU_REGIONS_AM64X_AM243X_H_

/* SoC address of ICSSG instance i (ICSSG1 is 0x80000 above ICSSG0) */
#define ICSSG_SYS_BASE(i)       (0x30000000U + ((i) * 0x80000U))

/*******************************************************************************
 *  Memories of one ICSSG instance: PRU0/PRU1 data RAM and shared RAM
 *  X(name, base, size, read offset, max read bytes)
 *  i    : instance number as a literal (0 or 1)
 *  tag  : "LOC" or "SYS"
 *  base : base address of the instance in the view being measured
 ******************************************************************************/
#define ICSSG_MEMS(X, i, tag, base) \
    X("ICSSG" #i "_D0_" tag, (base) + 0x00000U, 0x2000U,  0x100U, 64U) \
    X("ICSSG" #i "_D1_" tag, (base) + 0x02000U, 0x2000U,  0x100U, 64U) \
    X("ICSSG" #i "_SR_" tag, (base) + 0x10000U, 0x10000U, 0x100U, 64U)

/*******************************************************************************
 *  Peripherals / registers of one ICSSG instance (offsets from the instance
 *  base). Sizes are conservative lower bounds, only used to keep reads inside
 *  the block. The UART is limited to 4 byte reads.
 *  Reads of some of these can have side effects, hence the opt-in switch.
 ******************************************************************************/
#define ICSSG_PERIPHS(X, i, base) \
    X("ICSSG" #i "_INTC",           (base) + 0x20000U, 0x2000U, 0U, 64U) \
    X("ICSSG" #i "_CFG",            (base) + 0x26000U, 0x200U,  0U, 64U) \
    X("ICSSG" #i "_UART",           (base) + 0x28000U, 0x40U,   0U,  4U) \
    X("ICSSG" #i "_IEP0",           (base) + 0x2E000U, 0x1000U, 0U, 64U) \
    X("ICSSG" #i "_IEP1",           (base) + 0x2F000U, 0x1000U, 0U, 64U) \
    X("ICSSG" #i "_ECAP",           (base) + 0x30000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_MII_RT",         (base) + 0x32000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_MDIO",           (base) + 0x32400U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_MII_G_RT",       (base) + 0x33000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PRU0_CTRL",      (base) + 0x22000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PRU1_CTRL",      (base) + 0x24000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_RTU0_CTRL",      (base) + 0x23000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_RTU1_CTRL",      (base) + 0x23800U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TX_PRU0_CTRL",   (base) + 0x25000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TX_PRU1_CTRL",   (base) + 0x25800U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PRU0_DEBUG",     (base) + 0x22400U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PRU1_DEBUG",     (base) + 0x24400U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_RTU0_DEBUG",     (base) + 0x23400U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_RTU1_DEBUG",     (base) + 0x23C00U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TX_PRU0_DEBUG",  (base) + 0x25400U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TX_PRU1_DEBUG",  (base) + 0x25C00U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PA_STAT",        (base) + 0x3C000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PA_STAT_QSTAT",  (base) + 0x27000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PA_STAT_CSTAT",  (base) + 0x2C000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_PROT",           (base) + 0x24C00U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_RAT_SLICE0",     (base) + 0x08000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_RAT_SLICE1",     (base) + 0x09000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TASKS_MGR_PRU0", (base) + 0x2A000U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TASKS_MGR_RTU0", (base) + 0x2A100U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TASKS_MGR_PRU1", (base) + 0x2A200U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TASKS_MGR_RTU1", (base) + 0x2A300U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TASKS_MGR_TX0",  (base) + 0x2A400U, 0x100U,  0U, 64U) \
    X("ICSSG" #i "_TASKS_MGR_TX1",  (base) + 0x2A500U, 0x100U,  0U, 64U)

/* MSRAM, 8 banks of 256 KB (always measured) */
#define MSRAM_BANKS(X) \
    X("MSRAM_BANK0", 0x70000000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK1", 0x70040000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK2", 0x70080000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK3", 0x700C0000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK4", 0x70100000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK5", 0x70140000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK6", 0x70180000U, 0x40000U, 0x100U, 64U) \
    X("MSRAM_BANK7", 0x701C0000U, 0x40000U, 0x100U, 64U)

/*******************************************************************************
 *  GPIO modules (SoC resources outside the ICSSG, SoC address map only)
 *  Each module has a 256 byte register region (TRM chapter 2, memory map).
 *  The read offset 0x20 is GPIO_IN_DATA01, the register a core reads to see
 *  the pin levels of banks 0 and 1. Only 4 byte reads are allowed: the other
 *  registers in the region are not benchmarked.
 *    GPIO0     (MAIN domain) 0x00600000
 *    GPIO1     (MAIN domain) 0x00601000
 *    MCU_GPIO0 (MCU domain)  0x04201000
 ******************************************************************************/
#define GPIO_IN_DATA01_OFFSET   0x20U

#define GPIO_MODULES(X) \
    X("GPIO0_IN_DATA01",     0x00600000U, 0x100U, GPIO_IN_DATA01_OFFSET, 4U) \
    X("GPIO1_IN_DATA01",     0x00601000U, 0x100U, GPIO_IN_DATA01_OFFSET, 4U) \
    X("MCU_GPIO0_IN_DATA01", 0x04201000U, 0x100U, GPIO_IN_DATA01_OFFSET, 4U)

/*******************************************************************************
 *  The region table
 ******************************************************************************/
static const PruBenchRegion gPruBenchRegions[] = {
#if PRU_BENCH_USE_ICSSG0
    /* Own instance: local view and through the OCP port */
    ICSSG_MEMS(PB_REGION, 0, "LOC", 0x00000000U)
    ICSSG_MEMS(PB_REGION, 0, "SYS", ICSSG_SYS_BASE(0))
#if PRU_BENCH_INCLUDE_PERIPHERALS
    ICSSG_PERIPHS(PB_REGION, 0, 0x00000000U)
#endif
#endif
#if PRU_BENCH_USE_ICSSG1
    /* Other instance: only reachable through the OCP port */
    ICSSG_MEMS(PB_REGION, 1, "SYS", ICSSG_SYS_BASE(1))
#if PRU_BENCH_INCLUDE_PERIPHERALS
    ICSSG_PERIPHS(PB_REGION, 1, ICSSG_SYS_BASE(1))
#endif
#endif
    MSRAM_BANKS(PB_REGION)
#if PRU_BENCH_INCLUDE_SOC_RESOURCES
    GPIO_MODULES(PB_REGION)
#endif
};

#endif /* PRU_REGIONS_AM64X_AM243X_H_ */

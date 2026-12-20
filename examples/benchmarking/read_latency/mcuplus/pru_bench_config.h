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
 *  \file   pru_bench_config.h
 *
 *  \brief  Compile time selection of what the read latency benchmark covers.
 *
 *          Every switch has a default and can be overridden either by editing
 *          the value below or by passing -D<NAME>=<value> to the compiler.
 *
 *          Always measured (mandatory): the data RAMs, the shared RAM and the
 *          MSRAM banks. The switches below only add to / narrow that set.
 */

#ifndef PRU_BENCH_CONFIG_H_
#define PRU_BENCH_CONFIG_H_

/*******************************************************************************
 *  Which ICSSG instance(s) are the read TARGETS
 *
 *  The benchmark firmware always runs on the PRU core selected in the app
 *  (ICSSG0 PRU0 today). This only selects which instance's memories and
 *  peripherals are read:
 *    PRU_BENCH_ICSSG0_ONLY : ICSSG0 targets (local and OCP view)
 *    PRU_BENCH_ICSSG1_ONLY : ICSSG1 targets (OCP view, cross-ICSSG)
 *    PRU_BENCH_ICSSG_BOTH  : both of the above
 ******************************************************************************/
#define PRU_BENCH_ICSSG0_ONLY           (0)
#define PRU_BENCH_ICSSG1_ONLY           (1)
#define PRU_BENCH_ICSSG_BOTH            (2)

#ifndef PRU_BENCH_ICSSG_SEL
#define PRU_BENCH_ICSSG_SEL             (PRU_BENCH_ICSSG_BOTH)
#endif

/*******************************************************************************
 *  Peripherals / registers of the selected ICSSG instance(s)
 *  (INTC, CFG, UART, IEP, ECAP, MII, MDIO, PRU control and debug, PA stats,
 *  protection, RAT, task managers).
 *    0 : memories only (default)
 *    1 : memories and all peripherals
 *  Some of these registers can have read side effects (for example the UART
 *  receive register), so they are opt-in.
 ******************************************************************************/
#ifndef PRU_BENCH_INCLUDE_PERIPHERALS
#define PRU_BENCH_INCLUDE_PERIPHERALS   (0)
#endif

/*******************************************************************************
 *  SoC resources outside the ICSSG
 *    0 : not included
 *    1 : included. Today this is the GPIO input data registers (AM64x/AM243x:
 *        MAIN GPIO0, MAIN GPIO1, MCU_GPIO0). DDR, OCMC and other peripherals
 *        are not implemented yet.
 *  The AM64x/AM243x host application (read_latency_example.c) defaults this
 *  to 1 before including this header.
 ******************************************************************************/
#ifndef PRU_BENCH_INCLUDE_SOC_RESOURCES
#define PRU_BENCH_INCLUDE_SOC_RESOURCES (0)
#endif

/*******************************************************************************
 *  Test parameters
 ******************************************************************************/
#ifndef PRU_BENCH_NUM_ITERATIONS
#define PRU_BENCH_NUM_ITERATIONS        (1000U)
#endif

/*******************************************************************************
 *  Derived switches (use these in #if, not the raw selection)
 ******************************************************************************/
#if (PRU_BENCH_ICSSG_SEL != PRU_BENCH_ICSSG0_ONLY) && \
    (PRU_BENCH_ICSSG_SEL != PRU_BENCH_ICSSG1_ONLY) && \
    (PRU_BENCH_ICSSG_SEL != PRU_BENCH_ICSSG_BOTH)
#error "PRU_BENCH_ICSSG_SEL must be PRU_BENCH_ICSSG0_ONLY, PRU_BENCH_ICSSG1_ONLY or PRU_BENCH_ICSSG_BOTH"
#endif

#define PRU_BENCH_USE_ICSSG0 \
    ((PRU_BENCH_ICSSG_SEL == PRU_BENCH_ICSSG0_ONLY) || (PRU_BENCH_ICSSG_SEL == PRU_BENCH_ICSSG_BOTH))
#define PRU_BENCH_USE_ICSSG1 \
    ((PRU_BENCH_ICSSG_SEL == PRU_BENCH_ICSSG1_ONLY) || (PRU_BENCH_ICSSG_SEL == PRU_BENCH_ICSSG_BOTH))

#endif /* PRU_BENCH_CONFIG_H_ */

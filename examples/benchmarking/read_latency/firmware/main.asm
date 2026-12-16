; Copyright (C) 2022 Texas Instruments Incorporated - http://www.ti.com/
;
; Redistribution and use in source and binary forms, with or without
; modification, are permitted provided that the following conditions
; are met:
;
; Redistributions of source code must retain the above copyright
; notice, this list of conditions and the following disclaimer.
;
; Redistributions in binary form must reproduce the above copyright
; notice, this list of conditions and the following disclaimer in the
; documentation and/or other materials provided with the
; distribution.
;
; Neither the name of Texas Instruments Incorporated nor the names of
; its contributors may be used to endorse or promote products derived
; from this software without specific prior written permission.
;
; THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
; "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
; LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
; A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
; OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
; SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
; LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
; DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
; THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
; (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
; OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

;************************************************************************************
;   File:     main.asm
;
;   Brief:    Template asm file example
;************************************************************************************

; CCS/makefile specific settings
    .retain     ; Required for building .out with assembly file
    .retainrefs ; Required for building .out with assembly file

    .global     main
    .sect       ".text"

;************************************* includes *************************************
; icss_constant_defines.inc: Defines symbols corresponding to Constant Table Entries
    .include "icss_constant_defines.inc"

    .asg	R2,	   TEMP_REG
    .asg    R3.w0, OFFSET_ADDR
    
    .asg    R4, NOP_REG_VAL
    .asg    R5, LBCO_REG_VAL
    .asg    R6, BASE_ADDRESS_VAL
    .asg    R7, BASE_ADDRESS_OFFSET_VAL
    .asg    R9, NUMBER_OF_LOAD_ITERATIONS_VAL
    .asg    R10, MIN_CYCLES_FOR_LOAD_TEST
    .asg    R11, MAX_CYCLES_FOR_LOAD_TEST
    .asg    R12, TOTAL_CYCLES_FOR_LOAD_TEST_LOW
    .asg    R13, TOTAL_CYCLES_FOR_LOAD_TEST_HIGH
    .asg    R14, READ_BUFFER  ; R14-R29 available for read buffer (64 bytes max)

; Shared RAM layout comes from the protocol header shared with the host apps
    .cdecls C, NOLIST
%{
#include "pru_bench_proto.h"
%}

START_EVENT_OFFSET                         .set       SMEM_START_EVENT_OFFSET
NOP_REG_VAL_OFFSET                         .set       SMEM_NOP_REG_VAL_OFFSET
LBCO_REG_VAL_OFFSET                        .set       SMEM_LBCO_REG_VAL_OFFSET
BASE_ADDRESS_VAL_OFFSET                    .set       SMEM_BASE_ADDRESS_OFFSET
BASE_ADDRESS_OFFSET_VAL_OFFSET             .set       SMEM_BASE_OFFSET_OFFSET
NUMBER_OF_LOAD_ITERATIONS_OFFSET           .set       SMEM_NUM_ITERATIONS_OFFSET
MINIMUM_CYCLES_FOR_LOAD_OFFSET             .set       SMEM_MIN_CYCLES_OFFSET
MAXIMUM_CYCLES_FOR_LOAD_OFFSET             .set       SMEM_MAX_CYCLES_OFFSET
TOTAL_CYCLES_FOR_LOAD_TEST_LOW_OFFSET      .set       SMEM_TOTAL_CYCLES_LOW_OFFSET
TOTAL_CYCLES_FOR_LOAD_TEST_HIGH_OFFSET     .set       SMEM_TOTAL_CYCLES_HIGH_OFFSET
PRU_READY_OFFSET                           .set       SMEM_PRU_READY_OFFSET

m_benchmark_read_latency    .macro  read_size

    lbco   &BASE_ADDRESS_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_VAL_OFFSET , 4
    lbco   &BASE_ADDRESS_OFFSET_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_OFFSET_VAL_OFFSET , 4
    lbco   &NUMBER_OF_LOAD_ITERATIONS_VAL, ICSS_SMEM_CONST, NUMBER_OF_LOAD_ITERATIONS_OFFSET , 4

    ; Clear the CYCLECOUNT field of the ICSSG_PRU_CYCLE Reg
    ldi32  TEMP_REG, 0
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0x0C , 4
    NOP
    NOP
    
    lbbo    &READ_BUFFER, BASE_ADDRESS_VAL, BASE_ADDRESS_OFFSET_VAL, read_size

    ; Load the cycle count
    lbco   &LBCO_REG_VAL, ICSS_PRU_CTRL_CONST, 0x0C , 4

    ;subtract the cycles which PRU would've needed to read the Cycle counter value
    sub    LBCO_REG_VAL, LBCO_REG_VAL, 3

    add    TOTAL_CYCLES_FOR_LOAD_TEST_LOW, TOTAL_CYCLES_FOR_LOAD_TEST_LOW, LBCO_REG_VAL
    adc    TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, 0

    ;check if this latency is the minimum
    qblt   SKIP_UPDATE_MIN_LATENCY?, LBCO_REG_VAL, MIN_CYCLES_FOR_LOAD_TEST
    mov    MIN_CYCLES_FOR_LOAD_TEST, LBCO_REG_VAL
SKIP_UPDATE_MIN_LATENCY?:

    ;check if this latency is the maximum
    qbgt   SKIP_UPDATE_MAX_LATENCY?, LBCO_REG_VAL, MAX_CYCLES_FOR_LOAD_TEST
    mov    MAX_CYCLES_FOR_LOAD_TEST, LBCO_REG_VAL
SKIP_UPDATE_MAX_LATENCY?:

    .endm   ;m_benchmark_read_latency

;********
;* MAIN *
;********

main:

init:
;----------------------------------------------------------------------------
;   Clear the register space
;   Before begining with the application, make sure all the registers are set
;   to 0. PRU has 32 - 4 byte registers: R0 to R31, with R30 and R31 being special
;   registers for output and input respectively.
;----------------------------------------------------------------------------

; Give the starting address and number of bytes to clear.
    zero	&r0, 120

    ; Point constant table entry C28 at the start of PRU shared RAM (0x00010000).
    ; C28 = 00nn_nn00h with nnnn = pointer[15:0], so 0x0100 selects shared RAM.
    ; After reset it points at this core's DMEM0, so without this every
    ; ICSS_SMEM_CONST access would land in DMEM0 instead of shared RAM.
    ldi     TEMP_REG, 0x0100
    sbco    &TEMP_REG, ICSS_PRU_CTRL_CONST, 0x28, 2

    ; Signal to R5 that PRU initialization is complete
    ldi32   TEMP_REG, PRU_READY_MAGIC
    sbco    &TEMP_REG, ICSS_SMEM_CONST, PRU_READY_OFFSET, 4

WAIT_FOR_TEST_TO_START:
    lbco    &TEMP_REG, ICSS_SMEM_CONST, START_EVENT_OFFSET, 4
    qbeq    WAIT_FOR_TEST_TO_START, TEMP_REG, 0
    qbeq    BENCHMARK_4_BYE_READ, TEMP_REG, 1
    qbeq    BENCHMARK_8_BYE_READ, TEMP_REG, 2
    qbeq    BENCHMARK_16_BYE_READ, TEMP_REG, 3
    qbeq    BENCHMARK_32_BYE_READ, TEMP_REG, 4
    qbeq    BENCHMARK_64_BYE_READ, TEMP_REG, 5

;******************************************************************************
;*                         4-BYTE READ BENCHMARK                              *
;*  Measures latency of 4-byte memory reads (uses R14)                        *
;*  Command: Write 1 to START_EVENT_OFFSET                                    *
;******************************************************************************
BENCHMARK_4_BYE_READ:
    ; Load the PRU_CONTROL register value
    lbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4
    ; Set the COUNTER_ENABLE(3) bit in the ICSSG_PRU_CONTROL register
    set    TEMP_REG, TEMP_REG, 3
    ; Write back the updated value
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4

    ; Clear the CYCLECOUNT field of the ICSSG_PRU_CYCLE Reg
    ldi32  TEMP_REG, 0
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0x0C , 4

    ; Check if the cycle counter is working fine by profiling 100 NOP instructions
    loop ENDLOOP_NOP_4, 100
    NOP
ENDLOOP_NOP_4:

    ; Load the cycle count
    lbco   &NOP_REG_VAL, ICSS_PRU_CTRL_CONST, 0x0C , 4
    ;subtract the cycles which PRU would've needed to read the Cycle counter value
    sub    NOP_REG_VAL, NOP_REG_VAL, 3
    ; Save the cycle count into the ICSS SMEM
    sbco   &NOP_REG_VAL, ICSS_SMEM_CONST, NOP_REG_VAL_OFFSET , 4

    lbco   &BASE_ADDRESS_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_VAL_OFFSET , 4
    lbco   &BASE_ADDRESS_OFFSET_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_OFFSET_VAL_OFFSET , 4
    lbco   &NUMBER_OF_LOAD_ITERATIONS_VAL, ICSS_SMEM_CONST, NUMBER_OF_LOAD_ITERATIONS_OFFSET , 4

    ldi32    MIN_CYCLES_FOR_LOAD_TEST, 0xFFFFFFFF
    ldi32    MAX_CYCLES_FOR_LOAD_TEST, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_LOW, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, 0x00000000

    loop   ENDLOOP_4BYTE_READ, NUMBER_OF_LOAD_ITERATIONS_VAL
    
    m_benchmark_read_latency    4

ENDLOOP_4BYTE_READ:

    ; Save the cycle count into the ICSS SMEM
    sbco   &MIN_CYCLES_FOR_LOAD_TEST, ICSS_SMEM_CONST, MINIMUM_CYCLES_FOR_LOAD_OFFSET , 4 * 4

    ldi32   TEMP_REG, 0
    sbco    &TEMP_REG, ICSS_SMEM_CONST, START_EVENT_OFFSET, 4
    jmp     WAIT_FOR_TEST_TO_START


;******************************************************************************
;*                         8-BYTE READ BENCHMARK                              *
;*  Measures latency of 8-byte memory reads (uses R14-R15)                    *
;*  Command: Write 2 to START_EVENT_OFFSET                                    *
;******************************************************************************
BENCHMARK_8_BYE_READ:
    ; Load the PRU_CONTROL register value
    lbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4
    ; Set the COUNTER_ENABLE(3) bit in the ICSSG_PRU_CONTROL register
    set    TEMP_REG, TEMP_REG, 3
    ; Write back the updated value
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4

    ; Load configuration from shared memory
    lbco   &BASE_ADDRESS_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_VAL_OFFSET , 4
    lbco   &BASE_ADDRESS_OFFSET_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_OFFSET_VAL_OFFSET , 4
    lbco   &NUMBER_OF_LOAD_ITERATIONS_VAL, ICSS_SMEM_CONST, NUMBER_OF_LOAD_ITERATIONS_OFFSET , 4

    ; Initialize min/max/total tracking registers
    ldi32    MIN_CYCLES_FOR_LOAD_TEST, 0xFFFFFFFF
    ldi32    MAX_CYCLES_FOR_LOAD_TEST, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_LOW, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, 0x00000000

    loop   ENDLOOP_8BYTE_READ, NUMBER_OF_LOAD_ITERATIONS_VAL
    
    m_benchmark_read_latency    8

ENDLOOP_8BYTE_READ:

    ; Save the results into the ICSS SMEM (min, max, total_low, total_high)
    sbco   &MIN_CYCLES_FOR_LOAD_TEST, ICSS_SMEM_CONST, MINIMUM_CYCLES_FOR_LOAD_OFFSET , 4 * 4

    ; Clear start event and wait for next test
    ldi32   TEMP_REG, 0
    sbco    &TEMP_REG, ICSS_SMEM_CONST, START_EVENT_OFFSET, 4
    jmp     WAIT_FOR_TEST_TO_START


;******************************************************************************
;*                        16-BYTE READ BENCHMARK                              *
;*  Measures latency of 16-byte memory reads (uses R14-R17)                   *
;*  Command: Write 3 to START_EVENT_OFFSET                                    *
;******************************************************************************
BENCHMARK_16_BYE_READ:
    ; Load the PRU_CONTROL register value
    lbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4
    ; Set the COUNTER_ENABLE(3) bit in the ICSSG_PRU_CONTROL register
    set    TEMP_REG, TEMP_REG, 3
    ; Write back the updated value
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4

    ; Load configuration from shared memory
    lbco   &BASE_ADDRESS_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_VAL_OFFSET , 4
    lbco   &BASE_ADDRESS_OFFSET_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_OFFSET_VAL_OFFSET , 4
    lbco   &NUMBER_OF_LOAD_ITERATIONS_VAL, ICSS_SMEM_CONST, NUMBER_OF_LOAD_ITERATIONS_OFFSET , 4

    ; Initialize min/max/total tracking registers
    ldi32    MIN_CYCLES_FOR_LOAD_TEST, 0xFFFFFFFF
    ldi32    MAX_CYCLES_FOR_LOAD_TEST, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_LOW, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, 0x00000000

    loop   ENDLOOP_16BYTE_READ, NUMBER_OF_LOAD_ITERATIONS_VAL
    
    m_benchmark_read_latency    16

ENDLOOP_16BYTE_READ:

    ; Save the results into the ICSS SMEM (min, max, total_low, total_high)
    sbco   &MIN_CYCLES_FOR_LOAD_TEST, ICSS_SMEM_CONST, MINIMUM_CYCLES_FOR_LOAD_OFFSET , 4 * 4

    ; Clear start event and wait for next test
    ldi32   TEMP_REG, 0
    sbco    &TEMP_REG, ICSS_SMEM_CONST, START_EVENT_OFFSET, 4
    jmp     WAIT_FOR_TEST_TO_START


;******************************************************************************
;*                        32-BYTE READ BENCHMARK                              *
;*  Measures latency of 32-byte memory reads (uses R14-R21)                   *
;*  Command: Write 4 to START_EVENT_OFFSET                                    *
;******************************************************************************
BENCHMARK_32_BYE_READ:
    ; Load the PRU_CONTROL register value
    lbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4
    ; Set the COUNTER_ENABLE(3) bit in the ICSSG_PRU_CONTROL register
    set    TEMP_REG, TEMP_REG, 3
    ; Write back the updated value
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4

    ; Load configuration from shared memory
    lbco   &BASE_ADDRESS_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_VAL_OFFSET , 4
    lbco   &BASE_ADDRESS_OFFSET_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_OFFSET_VAL_OFFSET , 4
    lbco   &NUMBER_OF_LOAD_ITERATIONS_VAL, ICSS_SMEM_CONST, NUMBER_OF_LOAD_ITERATIONS_OFFSET , 4

    ; Initialize min/max/total tracking registers
    ldi32    MIN_CYCLES_FOR_LOAD_TEST, 0xFFFFFFFF
    ldi32    MAX_CYCLES_FOR_LOAD_TEST, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_LOW, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, 0x00000000

    loop   ENDLOOP_32BYTE_READ, NUMBER_OF_LOAD_ITERATIONS_VAL
    
    m_benchmark_read_latency    32

ENDLOOP_32BYTE_READ:

    ; Save the results into the ICSS SMEM (min, max, total_low, total_high)
    sbco   &MIN_CYCLES_FOR_LOAD_TEST, ICSS_SMEM_CONST, MINIMUM_CYCLES_FOR_LOAD_OFFSET , 4 * 4

    ; Clear start event and wait for next test
    ldi32   TEMP_REG, 0
    sbco    &TEMP_REG, ICSS_SMEM_CONST, START_EVENT_OFFSET, 4
    jmp     WAIT_FOR_TEST_TO_START


;******************************************************************************
;*                        64-BYTE READ BENCHMARK                              *
;*  Measures latency of 64-byte memory reads (uses R14-R29)                   *
;*  Command: Write 5 to START_EVENT_OFFSET                                    *
;******************************************************************************
BENCHMARK_64_BYE_READ:
    ; Load the PRU_CONTROL register value
    lbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4
    ; Set the COUNTER_ENABLE(3) bit in the ICSSG_PRU_CONTROL register
    set    TEMP_REG, TEMP_REG, 3
    ; Write back the updated value
    sbco   &TEMP_REG, ICSS_PRU_CTRL_CONST, 0 , 4

    ; Load configuration from shared memory
    lbco   &BASE_ADDRESS_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_VAL_OFFSET , 4
    lbco   &BASE_ADDRESS_OFFSET_VAL, ICSS_SMEM_CONST, BASE_ADDRESS_OFFSET_VAL_OFFSET , 4
    lbco   &NUMBER_OF_LOAD_ITERATIONS_VAL, ICSS_SMEM_CONST, NUMBER_OF_LOAD_ITERATIONS_OFFSET , 4

    ; Initialize min/max/total tracking registers
    ldi32    MIN_CYCLES_FOR_LOAD_TEST, 0xFFFFFFFF
    ldi32    MAX_CYCLES_FOR_LOAD_TEST, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_LOW, 0x00000000
    ldi32    TOTAL_CYCLES_FOR_LOAD_TEST_HIGH, 0x00000000

    loop   ENDLOOP_64BYTE_READ, NUMBER_OF_LOAD_ITERATIONS_VAL
    
    m_benchmark_read_latency    64

ENDLOOP_64BYTE_READ:

    ; Save the results into the ICSS SMEM (min, max, total_low, total_high)
    sbco   &MIN_CYCLES_FOR_LOAD_TEST, ICSS_SMEM_CONST, MINIMUM_CYCLES_FOR_LOAD_OFFSET , 4 * 4

    ; Clear start event and wait for next test
    ldi32   TEMP_REG, 0
    sbco    &TEMP_REG, ICSS_SMEM_CONST, START_EVENT_OFFSET, 4
    jmp     WAIT_FOR_TEST_TO_START

    halt ; end of program
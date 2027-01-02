/*
*  Copyright (C) 2025 Texas Instruments Incorporated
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

/* Include necessary header files */
#include <kernel/dpl/DebugP.h>
#include <drivers/eqep.h>
#include "ti_drivers_config.h"
#include "ti_drivers_open_close.h"
#include "ti_board_open_close.h"
#include <string.h>
/* #include <drivers/pruicss/g_v0/cslr_icss_common.h> */
#include <kernel/dpl/CacheP.h>
#include <kernel/dpl/ClockP.h>
#include <drivers/pruicss.h>
#include "eqep_diagnostic.h"
#include <pru0_load_bin.h>
#include <pru1_load_bin.h>
#include <rtupru0_load_bin.h>
#include <rtupru1_load_bin.h>
#include <txpru0_load_bin.h>
#include <txpru1_load_bin.h>

#define CTR_EN (1 << 3)
/* Define offsets for each channel in DMEM */
#define DMEM_CHANNEL_SIZE  0x400  /* 1KB per channel                                 */
#define DMEM_CH0_OFFSET    0x0000 /* Channel 0 starts at base                        */
#define DMEM_CH1_OFFSET    0x400  /* Channel 1 starts at base + 1KB                  */
#define DMEM_CH2_OFFSET    0x800  /* Channel 2 starts at base + 2KB                  */
#define DMEM_CH3_OFFSET    0x0C00 /* Channel 3 (RTU_PRU1) starts in PRU1's DRAM bank */
#define DMEM_CH4_OFFSET    0x1000 /* Channel 4 (PRU1) starts in PRU1's DRAM bank     */
#define DMEM_CH5_OFFSET    0x1400 /* Channel 5 (TX_PRU1) starts in PRU1's DRAM bank  */

/* Define position offsets for each channel (4 bytes each) */
#define CH0_POSITION_OFFSET 0x1C     /* Base starting offset */
#define CH1_POSITION_OFFSET 0x20     /* 0x1C + 0x4           */
#define CH2_POSITION_OFFSET 0x24     /* 0x20 + 0x4           */
#define CH3_POSITION_OFFSET 0x28     /* 0x24 + 0x4           */
#define CH4_POSITION_OFFSET 0x2C     /* 0x28 + 0x4           */
#define CH5_POSITION_OFFSET 0x30     /* 0x2C + 0x4           */

/* Define phase-error counter offsets for each channel (PRU-write-only, R5F-read-only) */
#define CH0_PHASE_ERR_OFFSET 0x34
#define CH1_PHASE_ERR_OFFSET 0x38
#define CH2_PHASE_ERR_OFFSET 0x3C
#define CH3_PHASE_ERR_OFFSET 0x40
#define CH4_PHASE_ERR_OFFSET 0x44
#define CH5_PHASE_ERR_OFFSET 0x48

/* Define last-direction offsets for each channel (PRU-write-every-edge, R5F-read-only) */
#define CH0_LAST_DIR_OFFSET 0x64
#define CH1_LAST_DIR_OFFSET 0x68
#define CH2_LAST_DIR_OFFSET 0x6C
#define CH3_LAST_DIR_OFFSET 0x70
#define CH4_LAST_DIR_OFFSET 0x74
#define CH5_LAST_DIR_OFFSET 0x78


/* Define the delay after which we should print the results */
#define PRINT_DELAY         1000000U

/* Define the below line to enable mem_limit ring-buffer-wrap debug prints (Ch5 bench test) */
/* #define TEST_MEM_LIMIT_DEBUG */

/* Uncomment the line below to enable the pulse loss detection test, refer readme section 8c for more details */
/* #define TEST_PULSE_LOSS */

/* Uncomment the line below to enable the Z (index) pulse test. Must match Z_PULSE_ENABLE in firmware/include/macros.inc */
/* #define TEST_Z_PULSE */

/* TEST_PULSE_LOSS and TEST_Z_PULSE are mutually exclusive: both act on reverse
   (decrement) edges, so enabling both would misreport them. Must mirror
   PULSE_LOSS_DETECTION / Z_PULSE_ENABLE in firmware/include/macros.inc, where the
   same rule is enforced at assembly time. See readme sections 8c/8d. */
#if defined(TEST_PULSE_LOSS) && defined(TEST_Z_PULSE)
#error "TEST_PULSE_LOSS and TEST_Z_PULSE cannot both be defined (see readme sections 8c/8d)"
#endif

/* Number of active channels. With TEST_Z_PULSE defined the TX_PRU1 (Ch5)
   firmware is not loaded (see EQEP_pruss_load_run_fw), so only Ch0-Ch4 are
   active and Ch4 uses GPI13 as its Z pin (see memory.inc). Only NUM_CHANNELS
   handles are initialized and polled below. */
#ifdef TEST_Z_PULSE
#define NUM_CHANNELS 5
#else
#define NUM_CHANNELS 6
#endif

/* Used only for the Z print. Must match QPOSMAX in firmware/include/macros.inc (QPPR * 4 - 1) */
#define QPOSMAX_HOST        3999U

/* Define Pulse loss offsets for each channel, used only when the test is enabled */
#define CH0_PULSE_LOSS_OFFSET 0x7C
#define CH1_PULSE_LOSS_OFFSET 0x80
#define CH2_PULSE_LOSS_OFFSET 0x84
#define CH3_PULSE_LOSS_OFFSET 0x88
#define CH4_PULSE_LOSS_OFFSET 0x8C
#define CH5_PULSE_LOSS_OFFSET 0x90

/* Define Z pulse offsets for each channel (Z_LATCH u32, Z_CNT u32, PCEF u32), used only when the test is enabled */
#define CH0_Z_LATCH_OFFSET 0x94
#define CH1_Z_LATCH_OFFSET 0x98
#define CH2_Z_LATCH_OFFSET 0x9C
#define CH3_Z_LATCH_OFFSET 0xA0
#define CH4_Z_LATCH_OFFSET 0xA4
#define CH5_Z_LATCH_OFFSET 0xA8

#define CH0_Z_CNT_OFFSET 0x4C
#define CH1_Z_CNT_OFFSET 0x50
#define CH2_Z_CNT_OFFSET 0x54
#define CH3_Z_CNT_OFFSET 0x58
#define CH4_Z_CNT_OFFSET 0x5C
#define CH5_Z_CNT_OFFSET 0x60

#define CH0_PCEF_OFFSET 0xC4
#define CH1_PCEF_OFFSET 0xC8
#define CH2_PCEF_OFFSET 0xCC
#define CH3_PCEF_OFFSET 0xD0
#define CH4_PCEF_OFFSET 0xD4
#define CH5_PCEF_OFFSET 0xD8

/* Array of offsets for easier access */
static const uint32_t DMEM_OFFSETS[6] = {
    DMEM_CH0_OFFSET,
    DMEM_CH1_OFFSET,
    DMEM_CH2_OFFSET,
    DMEM_CH3_OFFSET,
    DMEM_CH4_OFFSET,
    DMEM_CH5_OFFSET
};

/* Define constants */
#define WRITE_PTR_OFFSET_MASK 0x0000FFFF
#define TIMESTAMP_MASK 0x00FFFFFF

/* Handle for PRUICSS instance */
PRUICSS_Handle gPruIcssXHandle;

/* Pointer to PRU DRAM */
void *gPru_dramx;
/*void *gPru_dramx_0;
  void *gPru_dramx_1;
  void *gPru_dramx_2;
   Pointer to PRU configuration */
static void *gPru_cfg;

ABZ_Handle ABZHandle[6];
ABZ_Config ABZInstance[6];
/* Define macros */
#define PRU_CLK_FREQ 300000000
#define EQEP_EDGE_THRESHOLD 4  /* edges to accumulate before processing — must match PRU firmware */

void EQEP_Get_Speed_ABZ(uint8_t channel);
void EQEP_get_speed_RT(uint8_t channel);
void EQEP_Get_position_ABZ(void);
void EQEP_PRU_clearPhaseErrorFlag(uint8_t channel);
void EQEP_PRU_clearPulseLossFlag(uint8_t channel);
void EQEP_PRU_clearPcefFlag(uint8_t channel);

/* Set once the PCEF event print has been issued for a channel, re-armed by EQEP_PRU_clearPcefFlag() */
static uint8_t pcef_printed[6];
void create_lut(void);  /* Remove static keyword from the implementation */
void ABZ_enable_load_share_mode(void *pruCfg, uint32_t pruSlice);
void EQEP_pruss_load_run_fw(void);
void ABZ_PRU_ICSS_Init(PRUICSS_Handle handle, ABZ_Handle ABZHandle, uint8_t pru_core);
void EQEP_diagnostic_main(void *args);

/**
 * Load and run firmware on specified PRU core
 *
 * @param handle: PRUICSS handle
 * @param pru_core: PRU core number
 * @param fw_image: Pointer to firmware image array
 * @param fw_size: Size of firmware image in bytes
 */
void EQEP_pruss_load_run_fw(void)
{
    /* PRU0 Cores
       Disable all cores */
    PRUICSS_disableCore(gPruIcssXHandle, PRUICSS_RTU_PRU0);    /* ch0 */ 
    PRUICSS_disableCore(gPruIcssXHandle, PRUICSS_PRU0);        /* ch1 */
    PRUICSS_disableCore(gPruIcssXHandle, PRUICSS_TX_PRU0);     /* ch2 */

    /* Enable Load Share mode */
    gPru_cfg = (void *)(((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->cfgRegBase);
    ABZ_enable_load_share_mode(gPru_cfg, PRUICSS_PRU0);

    /* Load firmware for each channel */
    PRUICSS_writeMemory(gPruIcssXHandle, PRUICSS_IRAM_RTU_PRU(PRUICSS_PRU0),
        0, (uint32_t *) RTUPRU0Firmware_0,
        sizeof(RTUPRU0Firmware_0));

    PRUICSS_writeMemory(gPruIcssXHandle, PRUICSS_IRAM_PRU(PRUICSS_PRU0),
        0, (uint32_t *) PRU0Firmware_0,
        sizeof(PRU0Firmware_0));

    PRUICSS_writeMemory(gPruIcssXHandle, PRUICSS_IRAM_TX_PRU(PRUICSS_PRU0),
        0, (uint32_t *) TXPRU0Firmware_0,
        sizeof(TXPRU0Firmware_0));

    /* Reset cores */
    PRUICSS_resetCore(gPruIcssXHandle, PRUICSS_RTU_PRU0);
    PRUICSS_resetCore(gPruIcssXHandle, PRUICSS_PRU0);
    PRUICSS_resetCore(gPruIcssXHandle, PRUICSS_TX_PRU0);

    /* Run firmware */
    PRUICSS_enableCore(gPruIcssXHandle, PRUICSS_RTU_PRU0);
    PRUICSS_enableCore(gPruIcssXHandle, PRUICSS_PRU0);
    PRUICSS_enableCore(gPruIcssXHandle, PRUICSS_TX_PRU0);

    /* PRU1 Cores
       Disable all cores */
    PRUICSS_disableCore(gPruIcssXHandle, PRUICSS_RTU_PRU1);    /* ch0 */
    PRUICSS_disableCore(gPruIcssXHandle, PRUICSS_PRU1);        /* ch1 */
    PRUICSS_disableCore(gPruIcssXHandle, PRUICSS_TX_PRU1);     /* ch2 */

   /* Enable Load Share mode */
   gPru_cfg = (void *)(((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->cfgRegBase);
   ABZ_enable_load_share_mode(gPru_cfg, PRUICSS_PRU1);

   /* Load firmware for each channel */
   PRUICSS_writeMemory(gPruIcssXHandle, PRUICSS_IRAM_RTU_PRU(PRUICSS_PRU1),
       0, (uint32_t *) RTUPRU1Firmware_0,
       sizeof(RTUPRU1Firmware_0));

   PRUICSS_writeMemory(gPruIcssXHandle, PRUICSS_IRAM_PRU(PRUICSS_PRU1),
       0, (uint32_t *) PRU1Firmware_0,
       sizeof(PRU1Firmware_0));

   /* With TEST_Z_PULSE defined, channel 5 (TX_PRU1) is not used: its GPI13 pin
      becomes channel 4's (PRU1) Z input (see memory.inc), so no firmware is
      loaded or started on TX_PRU1 and only 5 channels are active. The core
      stays disabled (line above) and Ch5 reads as all-zero in the poll loop. */
#ifndef TEST_Z_PULSE
   PRUICSS_writeMemory(gPruIcssXHandle, PRUICSS_IRAM_TX_PRU(PRUICSS_PRU1),
       0, (uint32_t *) TXPRU1Firmware_0,
       sizeof(TXPRU1Firmware_0));
#endif

   /* Reset cores */
   PRUICSS_resetCore(gPruIcssXHandle, PRUICSS_RTU_PRU1);
   PRUICSS_resetCore(gPruIcssXHandle, PRUICSS_PRU1);
#ifndef TEST_Z_PULSE
   PRUICSS_resetCore(gPruIcssXHandle, PRUICSS_TX_PRU1);
#endif

   /* Run firmware */
   PRUICSS_enableCore(gPruIcssXHandle, PRUICSS_RTU_PRU1);
   PRUICSS_enableCore(gPruIcssXHandle, PRUICSS_PRU1);
#ifndef TEST_Z_PULSE
   PRUICSS_enableCore(gPruIcssXHandle, PRUICSS_TX_PRU1);
#endif
}
/* Function to initialize PRU ICSS */
void ABZ_PRU_ICSS_Init(PRUICSS_Handle handle, ABZ_Handle ABZHandle, uint8_t pru_core)
{
    /* Disable PRU core */ 
    PRUICSS_disableCore(handle, pru_core);

    /* Clear ICSS0 PRU data RAM */
    gPru_dramx = (void *)((((PRUICSS_HwAttrs *)(handle->hwAttrs))->baseAddr) + PRUICSS_DATARAM(pru_core));
    memset(gPru_dramx, 0, (4 * 1024));

    /* Initialize ICSS interrupt controller */
    gPru_cfg = (void *)(((PRUICSS_HwAttrs *)(handle->hwAttrs))->cfgRegBase);
    PRUICSS_intcInit(handle, &icss0_intc_initdata);
}

int32_t idx=0;

/* Main function */
void pru_eqep_example_main(void *args)
{
    int32_t status;
    /* Open drivers and board */
    Drivers_open();
    status = Board_driversOpen();

    DebugP_assert(SystemP_SUCCESS == status);

    /* Initialize PRU ICSS with single handle */
    gPruIcssXHandle = PRUICSS_open(CONFIG_PRU_ICSS0);

    /*
    * Set the constant table C28 for TX_PRUs. Configure the constant table C28 to point to the TX cycle
    * counter. The counter is needed in firmware for adding waits and time-stamps.
    */
    PRUICSS_setConstantTblEntry(gPruIcssXHandle, PRUICSS_TX_PRU0, PRUICSS_CONST_TBL_ENTRY_C28, 0x250);
    PRUICSS_setConstantTblEntry(gPruIcssXHandle, PRUICSS_TX_PRU1, PRUICSS_CONST_TBL_ENTRY_C28, 0x258);

    /* Only the active channels are initialized. With TEST_Z_PULSE defined,
       NUM_CHANNELS is 5 and ABZHandle[5] is left untouched — its firmware is
       never loaded (EQEP_pruss_load_run_fw) and its field pointers below are
       guarded out; nothing in the polling path references it. */
    for(int i=0; i<NUM_CHANNELS; i++)
    {
        ABZHandle[i] = &ABZInstance[i];

        /* Use single handle for all channel configurations */
        ABZHandle[i]->baseMemAddr0 = (uint32_t *)(
            ((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->pru0DramBase +
            DMEM_OFFSETS[i]
        );
        ABZHandle[i]->baseMemAddr1 = (uint32_t *)(
            ((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->pru1DramBase +
            i*4
        );
        ABZHandle[i]->icssHandle = gPruIcssXHandle;
        ABZHandle[i]->QPOSCOUNT = 0;
        ABZHandle[i]->read_ptr = ABZHandle[i]->baseMemAddr0;
        ABZHandle[i]->write_ptr = ABZHandle[i]->baseMemAddr1;
        ABZHandle[i]->mem_limit=DMEM_CHANNEL_SIZE;
        if(i<3) ABZHandle[i]->pru_slice=0;
        else ABZHandle[i]->pru_slice=1;
    }
    ABZHandle[0]->position_base = (void *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_POSITION_OFFSET);
    ABZHandle[1]->position_base = (void *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_POSITION_OFFSET);
    ABZHandle[2]->position_base = (void *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_POSITION_OFFSET);
    ABZHandle[3]->position_base = (void *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_POSITION_OFFSET);
    ABZHandle[4]->position_base = (void *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_POSITION_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->position_base = (void *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_POSITION_OFFSET);
#endif

    ABZHandle[0]->phase_err_base = (uint32_t *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_PHASE_ERR_OFFSET);
    ABZHandle[1]->phase_err_base = (uint32_t *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_PHASE_ERR_OFFSET);
    ABZHandle[2]->phase_err_base = (uint32_t *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_PHASE_ERR_OFFSET);
    ABZHandle[3]->phase_err_base = (uint32_t *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_PHASE_ERR_OFFSET);
    ABZHandle[4]->phase_err_base = (uint32_t *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_PHASE_ERR_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->phase_err_base = (uint32_t *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_PHASE_ERR_OFFSET);
#endif

    ABZHandle[0]->last_dir_base = (uint8_t *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_LAST_DIR_OFFSET);
    ABZHandle[1]->last_dir_base = (uint8_t *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_LAST_DIR_OFFSET);
    ABZHandle[2]->last_dir_base = (uint8_t *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_LAST_DIR_OFFSET);
    ABZHandle[3]->last_dir_base = (uint8_t *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_LAST_DIR_OFFSET);
    ABZHandle[4]->last_dir_base = (uint8_t *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_LAST_DIR_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->last_dir_base = (uint8_t *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_LAST_DIR_OFFSET);
#endif

    ABZHandle[0]->pulse_loss_base = (uint32_t *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_PULSE_LOSS_OFFSET);
    ABZHandle[1]->pulse_loss_base = (uint32_t *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_PULSE_LOSS_OFFSET);
    ABZHandle[2]->pulse_loss_base = (uint32_t *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_PULSE_LOSS_OFFSET);
    ABZHandle[3]->pulse_loss_base = (uint32_t *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_PULSE_LOSS_OFFSET);
    ABZHandle[4]->pulse_loss_base = (uint32_t *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_PULSE_LOSS_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->pulse_loss_base = (uint32_t *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_PULSE_LOSS_OFFSET);
#endif

    ABZHandle[0]->z_latch_base = (uint32_t *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_Z_LATCH_OFFSET);
    ABZHandle[1]->z_latch_base = (uint32_t *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_Z_LATCH_OFFSET);
    ABZHandle[2]->z_latch_base = (uint32_t *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_Z_LATCH_OFFSET);
    ABZHandle[3]->z_latch_base = (uint32_t *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_Z_LATCH_OFFSET);
    ABZHandle[4]->z_latch_base = (uint32_t *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_Z_LATCH_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->z_latch_base = (uint32_t *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_Z_LATCH_OFFSET);
#endif

    ABZHandle[0]->z_cnt_base = (uint32_t *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_Z_CNT_OFFSET);
    ABZHandle[1]->z_cnt_base = (uint32_t *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_Z_CNT_OFFSET);
    ABZHandle[2]->z_cnt_base = (uint32_t *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_Z_CNT_OFFSET);
    ABZHandle[3]->z_cnt_base = (uint32_t *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_Z_CNT_OFFSET);
    ABZHandle[4]->z_cnt_base = (uint32_t *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_Z_CNT_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->z_cnt_base = (uint32_t *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_Z_CNT_OFFSET);
#endif

    ABZHandle[0]->pcef_base = (uint32_t *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + CH0_PCEF_OFFSET);
    ABZHandle[1]->pcef_base = (uint32_t *)((uint32_t)(ABZHandle[1]->baseMemAddr1) + CH0_PCEF_OFFSET);
    ABZHandle[2]->pcef_base = (uint32_t *)((uint32_t)(ABZHandle[2]->baseMemAddr1) + CH0_PCEF_OFFSET);
    ABZHandle[3]->pcef_base = (uint32_t *)((uint32_t)(ABZHandle[3]->baseMemAddr1) + CH0_PCEF_OFFSET);
    ABZHandle[4]->pcef_base = (uint32_t *)((uint32_t)(ABZHandle[4]->baseMemAddr1) + CH0_PCEF_OFFSET);
#ifndef TEST_Z_PULSE
    ABZHandle[5]->pcef_base = (uint32_t *)((uint32_t)(ABZHandle[5]->baseMemAddr1) + CH0_PCEF_OFFSET);
#endif
    
    /* Initialize PRU ICSS for each channel */
    /* PRU0 cores */
    ABZ_PRU_ICSS_Init(gPruIcssXHandle, ABZHandle[0], PRUICSS_RTU_PRU0);
    ABZ_PRU_ICSS_Init(gPruIcssXHandle, ABZHandle[1], PRUICSS_PRU0);
    ABZ_PRU_ICSS_Init(gPruIcssXHandle, ABZHandle[2], PRUICSS_TX_PRU0);
    /* PRU1 cores */
    ABZ_PRU_ICSS_Init(gPruIcssXHandle, ABZHandle[3], PRUICSS_RTU_PRU1);
    ABZ_PRU_ICSS_Init(gPruIcssXHandle, ABZHandle[4], PRUICSS_PRU1);
#ifndef TEST_Z_PULSE
    /* Ch5 (TX_PRU1) init skipped in Z mode: its firmware is never loaded and
       GPI13 is reused as Ch4's Z pin. PRU1's init above already cleared the
       shared slice-1 DRAM (load-share mode). */
    ABZ_PRU_ICSS_Init(gPruIcssXHandle, ABZHandle[5], PRUICSS_TX_PRU1);
#endif
    /* enable cycle counter */
    HW_WR_REG32((void *)((((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->baseAddr) + CSL_ICSS_G_PR1_RTU0_PR1_RTU0_IRAM_REGS_BASE), CTR_EN);   /* RTU_PRU Core */
    HW_WR_REG32((void *)((((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->baseAddr) + CSL_ICSS_G_PR1_PDSP0_IRAM_REGS_BASE), CTR_EN);
    HW_WR_REG32((void *)((((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->baseAddr) + CSL_ICSS_G_PR1_PDSP_TX0_IRAM_REGS_BASE), CTR_EN);        /* TX_PRU Core  */

    HW_WR_REG32((void *)((((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->baseAddr) + CSL_ICSS_G_PR1_RTU1_PR1_RTU1_IRAM_REGS_BASE), CTR_EN);   /* RTU_PRU Core */
    HW_WR_REG32((void *)((((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->baseAddr) + CSL_ICSS_G_PR1_PDSP1_IRAM_REGS_BASE), CTR_EN);
    HW_WR_REG32((void *)((((PRUICSS_HwAttrs *)(gPruIcssXHandle->hwAttrs))->baseAddr) + CSL_ICSS_G_PR1_PDSP_TX1_IRAM_REGS_BASE), CTR_EN);        /* TX_PRU Core  */

    create_lut();

    /* Startup sync: initialize read_ptr_offset to current write_ptr_offset so
     * stale edges accumulated before R5F init are not processed */
    for (int i = 0; i < NUM_CHANNELS; i++)
    {
        ABZHandle[i]->read_ptr_offset  = HW_RD_REG32(ABZHandle[i]->baseMemAddr1) & WRITE_PTR_OFFSET_MASK;
        ABZHandle[i]->write_ptr_offset = ABZHandle[i]->read_ptr_offset;
    }
    /* Load and run firmware */
    EQEP_pruss_load_run_fw();

    /* Log messages */ 
    DebugP_log("\r\n ABZ setup finished\n");
    DebugP_log("EQEP Position Speed Test Started ...\r\n");
#ifdef TEST_PULSE_LOSS
    DebugP_log("Pulse loss test active, if pulse loss detected, the corresponding field pulse_loss_flag will be set logged below otherwise it will remain 0...\r\n");
#endif
    uint64_t last_print_us = ClockP_getTimeUsec();

    /* Main polling loop */
    while (1)
    {
        for (int ch = 0; ch < NUM_CHANNELS; ch++)
        {
            uint32_t curr_write_ptr_offset = HW_RD_REG32(ABZHandle[ch]->baseMemAddr1) & WRITE_PTR_OFFSET_MASK;

            /* Calculate edges accumulated since last processed (handles ring buffer wraparound) */
            uint32_t edge_delta;
            if (curr_write_ptr_offset >= ABZHandle[ch]->read_ptr_offset)
                edge_delta = (curr_write_ptr_offset - ABZHandle[ch]->read_ptr_offset) / 4;
            else
            {
                edge_delta = (ABZHandle[ch]->mem_limit - ABZHandle[ch]->read_ptr_offset + curr_write_ptr_offset) / 4;
#ifdef TEST_MEM_LIMIT_DEBUG
                DebugP_log("\r\n[MEM_LIMIT BUG] Ch%d wrap: mem_limit=0x%x (should be 0x%x) "
                    "read_ptr_offset=0x%x write_ptr_offset=0x%x -> edge_delta=%d\n",
                    ch, ABZHandle[ch]->mem_limit, DMEM_CHANNEL_SIZE,
                    ABZHandle[ch]->read_ptr_offset, curr_write_ptr_offset, edge_delta);
#endif
            }

            /* Phase error shadow-compare: PRU increments its counter on invalid
             * A/B transitions; R5F only ever reads it and diffs against its own
             * last-seen value. Checked every pass, not gated by edge_delta, so
             * a phase error is never missed even if position/speed processing
             * hasn't hit threshold yet. */
            uint32_t curr_phase_err_count = HW_RD_REG32((uint32_t)ABZHandle[ch]->phase_err_base);
            if (curr_phase_err_count != ABZHandle[ch]->phase_err_count_last_seen)
            {
                ABZHandle[ch]->phase_error_flag = 1;
                ABZHandle[ch]->phase_err_count_last_seen = curr_phase_err_count;
            }
            ABZHandle[ch]->phase_err_count = curr_phase_err_count;

            /* QPOS/direction read: same ungated-every-pass treatment as the
             * phase-error read above. QPOS is a point-in-time snapshot with
             * no batching requirement of its own — gating it behind
             * EQEP_EDGE_THRESHOLD (as before) meant a trailing sub-threshold
             * edge_delta at idle never got picked up, unlike interrupt-mode
             * (eqep_diagnostic.c), which reads QPOS on every ISR entry with
             * no equivalent gate. That gating mismatch was the source of the
             * position-count divergence between the two modes. */
            ABZHandle[ch]->QPOSCOUNT  = HW_RD_REG32((uint32_t)ABZHandle[ch]->position_base);

            /* Direction comes straight from firmware's last-processed-edge
             * value (1 = increment, 2 = decrement).
             *
             * Intentionally sticky at idle, matching the real eQEP
             * peripheral's QEPSTS[QDF] direction flag,
             * which also holds the last-detected direction rather than
             * reverting to a neutral value when motion stops */
            uint8_t last_dir = HW_RD_REG8((uint32_t)ABZHandle[ch]->last_dir_base);
            if      (last_dir == 1) ABZHandle[ch]->direction =  1;
            else if (last_dir == 2) ABZHandle[ch]->direction = -1;

#ifdef TEST_PULSE_LOSS
            /* Latch sticky flag when the PRU-owned pulse-loss counter changes.
               Phase errors are reported separately via phase_error_flag. */
            uint32_t curr_pulse_loss_count = HW_RD_REG32((uint32_t)ABZHandle[ch]->pulse_loss_base);
            if (curr_pulse_loss_count != ABZHandle[ch]->pulse_loss_count_last_seen)
            {
                ABZHandle[ch]->pulse_loss_flag = 1;
                ABZHandle[ch]->pulse_loss_count_last_seen = curr_pulse_loss_count;
            }
            /* We can track the total number of times pulse loss was seen with pulse_loss_count field for each channel */
            ABZHandle[ch]->pulse_loss_count = curr_pulse_loss_count;
#endif
#ifdef TEST_Z_PULSE
            /* Firmware increments the PRU-owned marker counter (Z_CNT) at each index marker, after
               latching QPOS to Z_LATCH. Host only reads Z_CNT and diffs it against its last value.
               PCEF is a PRU-owned u32 counter too (single-writer rule, like PHASE_ERR_CNT and the
               pulse-loss counter): the host only reads and diffs it, never writes it, so no PCEF
               event can be lost to a host clear. */
            uint32_t curr_z_cnt = HW_RD_REG32((uint32_t)ABZHandle[ch]->z_cnt_base);
            if (curr_z_cnt != ABZHandle[ch]->z_cnt_last_seen)
            {
                /* Read the latch after the counter so it holds the most recent marker */
                ABZHandle[ch]->z_latch = HW_RD_REG32((uint32_t)ABZHandle[ch]->z_latch_base);
                uint32_t markers_missed = (curr_z_cnt - ABZHandle[ch]->z_cnt_last_seen) - 1;
                ABZHandle[ch]->z_event_count = curr_z_cnt;
                ABZHandle[ch]->z_cnt_last_seen = curr_z_cnt;
                /* Event print, one line per index marker. Latched QPOS should be QPOSMAX (3999)
                   for a forward marker or 0 for a reverse marker; anything else is a position error.
                   The very first marker after boot only locks the A/B transition and is not checked. */
                DebugP_log("[Z] Ch%d marker #%d: latched QPOS=%d, QPOS after reset=%d, dir=%d, PCEF=%d\r\n",
                    ch, ABZHandle[ch]->z_event_count, ABZHandle[ch]->z_latch,
                    HW_RD_REG32((uint32_t)ABZHandle[ch]->position_base),
                    ABZHandle[ch]->direction,
                    HW_RD_REG32((uint32_t)ABZHandle[ch]->pcef_base));
                if (markers_missed > 0)
                {
                    DebugP_log("[Z] Ch%d WARNING: %d marker(s) overwritten before the host read them (latch shows the most recent)\r\n",
                        ch, markers_missed);
                }
            }
            /* PCEF counter: diff against last-seen, set the host-local sticky flag on change */
            uint32_t curr_pcef_count = HW_RD_REG32((uint32_t)ABZHandle[ch]->pcef_base);
            if (curr_pcef_count != ABZHandle[ch]->pcef_count_last_seen)
            {
                ABZHandle[ch]->pcef_flag = 1;
                ABZHandle[ch]->pcef_count_last_seen = curr_pcef_count;
            }
            ABZHandle[ch]->pcef_count = curr_pcef_count;
            {
                /* Print only when the flag first becomes set (one-shot) */
                if (ABZHandle[ch]->pcef_flag != 0 && pcef_printed[ch] == 0)
                {
                    pcef_printed[ch] = 1;
                    DebugP_log("[Z] Ch%d PCEF SET: index marker latched QPOS=%d, expected 0 or %d\r\n",
                        ch, ABZHandle[ch]->z_latch, QPOSMAX_HOST);
                }
            }
#endif
            if (edge_delta >= EQEP_EDGE_THRESHOLD)
            {
                ABZHandle[ch]->write_ptr_offset = curr_write_ptr_offset;
                EQEP_Get_Speed_ABZ(ch);
            }
        }

        /* Print status every 1 second 
        this is just for calculating that atleast 1(PRINT_DELAY) second has passed since the last print */
        uint64_t now_us = ClockP_getTimeUsec();
#ifndef TEST_PULSE_LOSS
        if ((now_us - last_print_us) >= PRINT_DELAY)
        {
#ifdef TEST_Z_PULSE
            /* Z pulse mode: TX_PRU1 (Ch5) firmware is not loaded, so Ch5 is
               inactive — print n/a instead of its all-zero readings */
            DebugP_log("\r\nSpeeds (Hz): Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=n/a\n",
                ABZHandle[0]->speed, ABZHandle[1]->speed, ABZHandle[2]->speed,
                ABZHandle[3]->speed, ABZHandle[4]->speed);
            DebugP_log("  Positions: Ch0=0x%x Ch1=0x%x Ch2=0x%x Ch3=0x%x Ch4=0x%x Ch5=n/a\n",
                ABZHandle[0]->QPOSCOUNT, ABZHandle[1]->QPOSCOUNT, ABZHandle[2]->QPOSCOUNT,
                ABZHandle[3]->QPOSCOUNT, ABZHandle[4]->QPOSCOUNT);
            DebugP_log("  Directions: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=n/a\n",
                ABZHandle[0]->direction, ABZHandle[1]->direction, ABZHandle[2]->direction,
                ABZHandle[3]->direction, ABZHandle[4]->direction);
            DebugP_log("  PhaseErr: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=n/a\n",
                ABZHandle[0]->phase_error_flag, ABZHandle[1]->phase_error_flag, ABZHandle[2]->phase_error_flag,
                ABZHandle[3]->phase_error_flag, ABZHandle[4]->phase_error_flag);
            DebugP_log("  Z markers: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=n/a\n",
                ABZHandle[0]->z_event_count, ABZHandle[1]->z_event_count, ABZHandle[2]->z_event_count,
                ABZHandle[3]->z_event_count, ABZHandle[4]->z_event_count);
            DebugP_log("  Z latched QPOS: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=n/a\n",
                ABZHandle[0]->z_latch, ABZHandle[1]->z_latch, ABZHandle[2]->z_latch,
                ABZHandle[3]->z_latch, ABZHandle[4]->z_latch);
            DebugP_log("  PCEF: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=n/a\n",
                ABZHandle[0]->pcef_flag, ABZHandle[1]->pcef_flag, ABZHandle[2]->pcef_flag,
                ABZHandle[3]->pcef_flag, ABZHandle[4]->pcef_flag);
#else
            DebugP_log("\r\nSpeeds (Hz): Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=%d\n",
                ABZHandle[0]->speed, ABZHandle[1]->speed, ABZHandle[2]->speed,
                ABZHandle[3]->speed, ABZHandle[4]->speed, ABZHandle[5]->speed);
            DebugP_log("  Positions: Ch0=0x%x Ch1=0x%x Ch2=0x%x Ch3=0x%x Ch4=0x%x Ch5=0x%x\n",
                ABZHandle[0]->QPOSCOUNT, ABZHandle[1]->QPOSCOUNT, ABZHandle[2]->QPOSCOUNT,
                ABZHandle[3]->QPOSCOUNT, ABZHandle[4]->QPOSCOUNT, ABZHandle[5]->QPOSCOUNT);
            DebugP_log("  Directions: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=%d\n",
                ABZHandle[0]->direction, ABZHandle[1]->direction, ABZHandle[2]->direction,
                ABZHandle[3]->direction, ABZHandle[4]->direction, ABZHandle[5]->direction);
            DebugP_log("  PhaseErr: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=%d\n",
                ABZHandle[0]->phase_error_flag, ABZHandle[1]->phase_error_flag, ABZHandle[2]->phase_error_flag,
                ABZHandle[3]->phase_error_flag, ABZHandle[4]->phase_error_flag, ABZHandle[5]->phase_error_flag);
#endif
            last_print_us = now_us;
        }
#else
        if ((now_us - last_print_us) >= PRINT_DELAY)
        {
            DebugP_log("\r\nPulse loss flag for channel: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=%d\n",
                ABZHandle[0]->pulse_loss_flag, ABZHandle[1]->pulse_loss_flag, ABZHandle[2]->pulse_loss_flag,
                ABZHandle[3]->pulse_loss_flag, ABZHandle[4]->pulse_loss_flag, ABZHandle[5]->pulse_loss_flag);
            DebugP_log("  PhaseErr: Ch0=%d Ch1=%d Ch2=%d Ch3=%d Ch4=%d Ch5=%d\n",
                ABZHandle[0]->phase_error_flag, ABZHandle[1]->phase_error_flag, ABZHandle[2]->phase_error_flag,
                ABZHandle[3]->phase_error_flag, ABZHandle[4]->phase_error_flag, ABZHandle[5]->phase_error_flag);
            last_print_us = now_us;
        }
#endif
    }



    /* Close drivers and board */
    Board_driversClose();
    Drivers_close();
}

/* Function to get speed and position of ABZ */
void EQEP_Get_Speed_ABZ(uint8_t channel)
{
    /* Calculate read pointer and write pointer */
    ABZHandle[channel]->read_ptr = (ABZHandle[channel]->baseMemAddr0) + (ABZHandle[channel]->read_ptr_offset) / 4;
    ABZHandle[channel]->write_ptr_offset = HW_RD_REG32(ABZHandle[channel]->baseMemAddr1) & WRITE_PTR_OFFSET_MASK;
    ABZHandle[channel]->write_ptr = (ABZHandle[channel]->baseMemAddr0) + (ABZHandle[channel]->write_ptr_offset) / 4;

    /* Get timestamps */
    ABZHandle[channel]->prev_ts = HW_RD_REG32(ABZHandle[channel]->read_ptr) & TIMESTAMP_MASK;
    ABZHandle[channel]->cur_ts = HW_RD_REG32(ABZHandle[channel]->write_ptr) & TIMESTAMP_MASK;

    /* Calculate speed and position */
    if (ABZHandle[channel]->read_ptr_offset > ABZHandle[channel]->write_ptr_offset)
    {
        /* Calculate delta time and edges */
        if (ABZHandle[channel]->prev_ts > ABZHandle[channel]->cur_ts)
            ABZHandle[channel]->delta_t = TIMESTAMP_MASK - ABZHandle[channel]->prev_ts + ABZHandle[channel]->cur_ts;
        else
            ABZHandle[channel]->delta_t = ABZHandle[channel]->cur_ts - ABZHandle[channel]->prev_ts;

        ABZHandle[channel]->edges = (ABZHandle[channel]->mem_limit - ABZHandle[channel]->read_ptr_offset + ABZHandle[channel]->write_ptr_offset) / 4;

        /* Calculate speed */
        ABZHandle[channel]->speed = ABZHandle[channel]->edges * ((PRU_CLK_FREQ) / (ABZHandle[channel]->delta_t));

#ifdef TEST_MEM_LIMIT_DEBUG
        {
            uint32_t correct_edges = (DMEM_CHANNEL_SIZE - ABZHandle[channel]->read_ptr_offset + ABZHandle[channel]->write_ptr_offset) / 4;
            uint32_t correct_speed = correct_edges * ((PRU_CLK_FREQ) / (ABZHandle[channel]->delta_t));
            DebugP_log("\r\n[MEM_LIMIT BUG] Ch%d speed-calc wrap: mem_limit=0x%x (should be 0x%x) "
                "read_ptr_offset=0x%x write_ptr_offset=0x%x delta_t=%d -> edges=%d speed=%d "
                "(correct: edges=%d speed=%d)\n",
                channel, ABZHandle[channel]->mem_limit, DMEM_CHANNEL_SIZE,
                ABZHandle[channel]->read_ptr_offset, ABZHandle[channel]->write_ptr_offset,
                ABZHandle[channel]->delta_t, ABZHandle[channel]->edges, ABZHandle[channel]->speed,
                correct_edges, correct_speed);
        }
#endif
    }
    else
    {
        /* Similar calculations for the else case */
        if (ABZHandle[channel]->prev_ts > ABZHandle[channel]->cur_ts)
            ABZHandle[channel]->delta_t = TIMESTAMP_MASK - ABZHandle[channel]->prev_ts + ABZHandle[channel]->cur_ts;
        else
            ABZHandle[channel]->delta_t = ABZHandle[channel]->cur_ts - ABZHandle[channel]->prev_ts;

        ABZHandle[channel]->edges = (ABZHandle[channel]->write_ptr_offset - ABZHandle[channel]->read_ptr_offset) / 4;
        ABZHandle[channel]->speed = ABZHandle[channel]->edges * ((PRU_CLK_FREQ) / (ABZHandle[channel]->delta_t));
    }


    /* Update pointers and counters */
    ABZHandle[channel]->prev_ts = ABZHandle[channel]->cur_ts;
    ABZHandle[channel]->read_ptr = ABZHandle[channel]->write_ptr;
    ABZHandle[channel]->read_ptr_offset = ABZHandle[channel]->write_ptr_offset;
    ABZHandle[channel]->iter++;
}

void create_lut(void)
{
    void *a_b_transition_base = (void *)((uint32_t)(ABZHandle[0]->baseMemAddr1) + 0xf0);

    /* STATE_00_00 (0000) No change*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x0, 0); 
    /* STATE_00_01 (0001) Decrement*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x1, 2); 
    /* STATE_00_10 (0010) Increment*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x2, 1);  
    /* STATE_00_11 (0011) - diagonal transition (00<->11 is invalid) -> phase error */
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x3, 3);  
    /* STATE_01_00 (0100) Increment*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x4, 1);  
    /* STATE_01_01 (0101) Invalid state (phase error)*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x5, 3);  
    /* STATE_01_10 (0110) - diagonal transition (01<->10 is invalid) -> phase error */
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x6, 3);  
    /* STATE_01_11 (0111) Decrement*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x7, 2); 
    /* STATE_10_00 (1000) Decrement*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x8, 2); 
    /* STATE_10_01 (1001) - diagonal transition (10<->01 is invalid) -> phase error */
    HW_WR_REG8((uint32_t)a_b_transition_base + 0x9, 3);  
    /* STATE_10_10 (1010) Invalid state (phase error)*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0xA, 3);  
    /* STATE_10_11 (1011) Increment*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0xB, 1);  
    /* STATE_11_00 (1100) - diagonal transition (11<->00 is invalid) -> phase error */
    HW_WR_REG8((uint32_t)a_b_transition_base + 0xC, 3); 
    /* STATE_11_01 (1101) Increment*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0xD, 1);  
    /* STATE_11_10 (1110) Decrement*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0xE, 2); 
    /* STATE_11_11 (1111) No change*/
    HW_WR_REG8((uint32_t)a_b_transition_base + 0xF, 0);  
}

void ABZ_enable_load_share_mode(void *pruCfg, uint32_t pruSlice)
{
    uint32_t regVal;
    if(pruSlice == 1)
    {
        regVal = HW_RD_REG32((uint8_t *)pruCfg + CSL_ICSSCFG_EDPRU1TXCFGREGISTER);
        regVal |= CSL_ICSSCFG_EDPRU1TXCFGREGISTER_PRU1_ENDAT_SHARE_EN_MASK;
        HW_WR_REG32((uint8_t *)pruCfg + CSL_ICSSCFG_EDPRU1TXCFGREGISTER, regVal);
    }
    else
    {
        regVal = HW_RD_REG32((uint8_t *)pruCfg + CSL_ICSSCFG_EDPRU0TXCFGREGISTER);
        regVal |= CSL_ICSSCFG_EDPRU0TXCFGREGISTER_PRU0_ENDAT_SHARE_EN_MASK;
        HW_WR_REG32((uint8_t *)pruCfg + CSL_ICSSCFG_EDPRU0TXCFGREGISTER, regVal);
    }
}
void EQEP_Get_position_ABZ(void)
{
    /* Update position and direction */
    for(int channel=0;channel<NUM_CHANNELS;channel++)
    {
        ABZHandle[channel]->QPOSCOUNT = HW_RD_REG32((uint32_t)ABZHandle[channel]->position_base);
        ABZHandle[0]->position_buffer[idx]=ABZHandle[channel]->QPOSCOUNT;
        idx++;
    }
        for(int channel=0;channel<NUM_CHANNELS;channel++)
        {
            /* See the last-direction note in the main polling loop above
             * (pru_eqep_example_main) — same firmware-published value,
             * not a QPOS diff. */
            uint8_t last_dir = HW_RD_REG8((uint32_t)ABZHandle[channel]->last_dir_base);
            if      (last_dir == 1) ABZHandle[channel]->direction =  1;
            else if (last_dir == 2) ABZHandle[channel]->direction = -1;
        }
   if(idx>=950) idx=0;
}
/**
 *  Clear the host-side phase-error flag for a channel.
 *
 *  Pseudocode:
 *      if channel is not in [0, 5]: log error and return without clearing
 *      ABZHandle[channel]->phase_error_flag = 0
 *
 *  Valid channels: 0 through 5 (one per PRU EQEP channel).
 *  Only clears the R5F-local flag; never touches PRU/DMEM (single-owner rule).
 */
void EQEP_PRU_clearPhaseErrorFlag(uint8_t channel)
{
    if (channel >= NUM_CHANNELS)
    {
        DebugP_log("EQEP_PRU_clearPhaseErrorFlag: invalid channel %d (must be 0-%d)\n", channel, NUM_CHANNELS-1);
        return;
    }
    /* Only clears the R5F-local flag; never touches PRU/DMEM (single-owner rule) */
    ABZHandle[channel]->phase_error_flag = 0;
}

/**
 *  Clear the host-side pulse-loss flag for a channel.
 *
 *  Pseudocode:
 *      if channel is not in [0, 5]: log error and return without clearing
 *      ABZHandle[channel]->pulse_loss_flag = 0
 *
 *  Valid channels: 0 through 5 (one per PRU EQEP channel).
 *  Only clears the R5F-local flag; never touches PRU/DMEM (single-owner rule).
 */
void EQEP_PRU_clearPulseLossFlag(uint8_t channel)
{
    if (channel >= NUM_CHANNELS)
    {
        DebugP_log("EQEP_PRU_clearPulseLossFlag: invalid channel %d (must be 0-%d)\n", channel, NUM_CHANNELS-1);
        return;
    }
    /* Only clears the R5F-local flag; never touches PRU/DMEM (single-owner rule) */
    ABZHandle[channel]->pulse_loss_flag = 0;
}

/**
 *  Clear the host-side position counter error flag (PCEF) for a channel.
 *
 *  Pseudocode:
 *      if channel is not in [0, 5]: log error and return without clearing
 *      ABZHandle[channel]->pcef_flag = 0
 *      re-arm the one-shot PCEF print for this channel
 *
 *  Valid channels: 0 through NUM_CHANNELS-1 (5 when TEST_Z_PULSE is defined —
 *  Ch5/TX_PRU1 is not loaded in the Z build and has no Z pin).
 *  PCEF is a PRU-owned u32 counter in DMEM1 (single-owner rule, like the phase-error
 *  and pulse-loss counters): the PRU increments it and the host only reads/diffs it.
 *  This function only clears the R5F-local flag; it never touches PRU/DMEM, so no
 *  PCEF event can be lost to a host clear.
 */
void EQEP_PRU_clearPcefFlag(uint8_t channel)
{
    if (channel >= NUM_CHANNELS)
    {
        DebugP_log("EQEP_PRU_clearPcefFlag: invalid channel %d (must be 0-%d)\n", channel, NUM_CHANNELS-1);
        return;
    }
    /* Only clears the R5F-local flag; never touches PRU/DMEM (single-owner rule) */
    ABZHandle[channel]->pcef_flag = 0;
    pcef_printed[channel] = 0;
}

void EQEP_get_speed_RT(uint8_t channel)
{

    /* Calculate speed */
    ABZHandle[channel]->write_ptr_offset = HW_RD_REG32(ABZHandle[channel]->baseMemAddr1) & WRITE_PTR_OFFSET_MASK;
    ABZHandle[channel]->write_ptr = (ABZHandle[channel]->baseMemAddr0) + (ABZHandle[channel]->write_ptr_offset) / 4;
    ABZHandle[channel]->delta_t = HW_RD_REG32(ABZHandle[channel]->write_ptr) & TIMESTAMP_MASK;
    ABZHandle[channel]->speed = ((PRU_CLK_FREQ) / (ABZHandle[channel]->delta_t));


}

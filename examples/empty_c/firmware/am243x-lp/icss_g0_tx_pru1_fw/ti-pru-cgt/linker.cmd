/*
 * AM243x_TX_PRU1.cmd
 *
 * Example Linker command file for linking programs built with the C compiler
 * on AM243x TX_PRU1 cores
 */

-cr		/* Link using C conventions */

/* Specify the System Memory Map */
MEMORY
{
      PAGE 0:
	/* 6 KB TX_PRU Instruction RAM */
	TX_PRU_IMEM	: org = 0x00000000 len = 0x00001800

      PAGE 1:
	/* Data RAMs */
	/* 8 KB PRU Data RAM 1; use only the first 4 KB for PRU1 and reserve
	 * the second 4 KB for RTU1 and Tx_PRU1 */
	PRU1_DMEM_1	: org = 0x00000000 len = 0x00001000	CREGISTER=24
	/* 8 KB PRU Data RAM 0; reserved completely for Slice0 cores - PRU0,
	 * RTU0 and Tx_PRU0; do not use for any Slice1 cores */
	PRU0_DMEM_0	: org = 0x00002000 len = 0x00001000	CREGISTER=25
	/* NOTE: Custom split of the second 4 KB of ICSS Data RAMs 0 and 1
	 * split equally between the corresponding RTU and Tx_PRU cores in
	 * each slice */
	RTU1_DMEM_1	: org = 0x00001000 len = 0x00000800
	TX_PRU1_DMEM_1	: org = 0x00001800 len = 0x00000800
	RTU0_DMEM_0	: org = 0x00003000 len = 0x00000800
	TX_PRU0_DMEM_0	: org = 0x00003800 len = 0x00000800

      PAGE 2:
	/* C28 needs to be programmed to point to SHAREDMEM, default is 0 */
	/* 64 KB PRU Shared RAM */
	PRU_SHAREDMEM	: org = 0x00010000 len = 0x00010000	CREGISTER=28

	/* Internal Peripherals */
	/* NOTE: Use full INTC length instead of 0x200 to match the pruIntc
	 * structure definition in pru_intc.h, ignoring the second Constant
	 * Register #6 that starts at 0x200 offset within INTC */
	PRU_INTC	: org = 0x00020000 len = 0x00001504	CREGISTER=0
	PRU_IEP1	: org = 0x0002F000 len = 0x00000100	CREGISTER=1
	PRU_IEP1_0x100	: org = 0x0002F100 len = 0x0000021C	CREGISTER=2
	PRU_ECAP	: org = 0x00030000 len = 0x00000060	CREGISTER=3
	PRU_CFG		: org = 0x00026000 len = 0x00000100	CREGISTER=4
	PRU_CFG_0x100	: org = 0x00026100 len = 0x00000098	CREGISTER=5
	/* XXX: PRU_INTC_0x200 is part of INTC space, and is therefore commented
	 * out as it conflicts with PRU_INTC size above. To use PRU_INTC_0x200,
	 * split up the pruIntc structure and CT_INTC variable in
	 * source/include/PROCESSOR/pru_intc.h */
	/*PRU_INTC_0x200: org = 0x00020200 len = 0x00001304	CREGISTER=6*/
	PRU_UART	: org = 0x00028000 len = 0x00000038	CREGISTER=7
	PRU_IEP0_0x100	: org = 0x0002E100 len = 0x0000021C	CREGISTER=8
	MII_G_RT	: org = 0x00033000 len = 0x00000F44	CREGISTER=9
	TM_CFG_TX_PRU1	: org = 0x0002A500 len = 0x0000004C	CREGISTER=10
	TX_PRU1_CTRL	: org = 0x00025800 len = 0x00000030	CREGISTER=11

	PA_STATS_QRAM	: org = 0x00027000 len = 0x00001000	CREGISTER=12
	PA_STATS_CRAM	: org = 0x0002C000 len = 0x00001000	CREGISTER=13
	MII_MDIO	: org = 0x00032400 len = 0x00000088	CREGISTER=21
	PRU_RTU_RAT1	: org = 0x00009000 len = 0x00000854	CREGISTER=22
	PRU_IEP0	: org = 0x0002E000 len = 0x00000100	CREGISTER=26
	MII_RT		: org = 0x00032000 len = 0x00000070	CREGISTER=27

	/* External Regions */
	/* Random length 0x100 assigned to the below regions */
	RSVD14		: org = 0x00024800 len = 0x00000100	CREGISTER=14
	RSVD15		: org = 0x60000000 len = 0x00000100	CREGISTER=15
	RSVD16		: org = 0x70000000 len = 0x00000100	CREGISTER=16
	RSVD17		: org = 0x80000000 len = 0x00000100	CREGISTER=17
	RSVD18		: org = 0x90000000 len = 0x00000100	CREGISTER=18
	RSVD19		: org = 0xA0000000 len = 0x00000100	CREGISTER=19
	RSVD20		: org = 0xB0000000 len = 0x00000100	CREGISTER=20
	RSVD23		: org = 0xC0000000 len = 0x00000100	CREGISTER=23
	/* Random length 0x10000 (max len value) assigned to programmable C29-31*/
	RSVD29		: org = 0xD0000000 len = 0x00010000	CREGISTER=29
	RSVD30		: org = 0xE0000000 len = 0x00010000	CREGISTER=30
	RSVD31		: org = 0xF0000000 len = 0x00010000	CREGISTER=31
}

/* Specify the sections allocation into memory */
SECTIONS {
	/* Forces _c_int00 to the start of Tx_PRU IRAM. Not necessary when loading
	   an ELF file, but useful when loading a binary */
	.text:_c_int00*	>  0x0, PAGE 0

	.text		>  TX_PRU_IMEM, PAGE 0
	/* All data RAM sections in one GROUP at the start of this core's data
	 * RAM partition. fill = 0 makes the uninitialised ones part of the
	 * hexpru data array (<prefix>_1), so the array always exists, starts
	 * at the partition start and also clears .stack and .bss. The MCU+
	 * host writes it at the partition start (MCU+ SDK PRU C loading
	 * guide, step 3). Keep the GROUP first in
	 * the partition. */
	GROUP (DATA_RAM) > TX_PRU1_DMEM_1, PAGE 1
	{
		.stack : fill = 0
		.bss : fill = 0
		.cio : fill = 0
		.data
		.switch
		.sysmem : fill = 0
		.cinit
		.rodata
		.rofardata
		.farbss : fill = 0
		.fardata
	}
}

# Read Latency Benchmark

## Introduction

This project measures PRU read latency. The R5F host loads PRU0 firmware, which
times reads of 4, 8, 16, 32, and 64 bytes from each target in the SoC region
table, and the host prints the results over UART.

Targets in the region table (`mcuplus/soc/pru_regions_am64x_am243x.h`):
- PRU subsystem memory: ICSSG PRU0/PRU1 data RAM and shared RAM, for both ICSSG
  instances, through the local view and the SoC (OCP) view
- PRU subsystem non-memory targets: INTC, CFG, UART, IEP, ECAP, MII/MDIO, PRU/RTU/TX
  control and debug registers, task managers, RAT, and PA_STAT. These are
  included only when `PRU_BENCH_INCLUDE_PERIPHERALS` is set. Some reads have
  side effects.
- SoC memory: MSRAM banks 0 to 7
- SoC non-memory targets: the GPIO input data register (`GPIO_IN_DATA01`, 4-byte
  reads only) of MAIN domain GPIO0, MAIN domain GPIO1, and MCU domain MCU_GPIO0.
  Included when `PRU_BENCH_INCLUDE_SOC_RESOURCES` is 1, which is the default for
  AM243x and AM64x in `read_latency_example.c`. Other SoC targets (DDR, OCMC,
  other peripherals) are not implemented.

Benchmark source files:
- `mcuplus/read_latency_example.c` — R5F host application
- `mcuplus/pru_bench_config.h` — compile-time options (ICSSG instance selection,
  iteration count)
- `mcuplus/pru_bench_regions.h` and `mcuplus/soc/` — per-SoC memory region table
- `pru_bench_proto.h` — shared-memory layout used by both the host and the PRU
  firmware
- `firmware/main.asm` — PRU0 firmware
- `mcuplus/tools/capture_uart.sh` — captures the UART output to a log file

## Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

Currently supported: AM243x and AM64x. Firmware for PRU1, RTU, and TX_PRU is not
included; it can be added later if needed.

## Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware   | Software                   |
| --------- | ---------- | -------------------------- |
| AM243x    | FIXME      | FIXME                      |
| AM64x     | FIXME      | FIXME                      |

## Overview

For more information about using this example to write your own PRU firmware,
refer to
[Creating a New Project in the OpenPRU Repo](../../../docs/open_pru_create_new_project.md).

## Steps to Run the Example

FIXME: Add run steps.

FIXME: Update every `example.syscfg` with the PRU clock frequencies before
running. The am243x-lp file is copied from the MCU+ SDK
(`examples/pru_io/empty/am243x-lp`). All other board files are copied from
`examples/empty`. None have been modified for this project.

Refer to the **PRU Academy > PRU Getting Started Labs** for steps to build,
load, and debug PRU firmware.

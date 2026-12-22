# Empty C Project

## Introduction

This example acts as a getting started point for PRU firmware development in
C, or mixed C and assembly.

## Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

## Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware   | Software                   |
| --------- | ---------- | -------------------------- |
| AM243x    | LP-AM243 rev E1 | MCU+ SDK 12.01.00.33, ti-cgt-pru 2.3.3, TI Arm Clang 4.0.4.LTS (R5F host), SysConfig 1.27.0, open-pru a5cceee plus this change |
| AM261x    | FIXME       | FIXME                       |
| AM263Px   | FIXME       | FIXME                       |
| AM263x    | FIXME       | FIXME                       |
| AM62x     | FIXME       | FIXME                       |
| AM64x     | FIXME       | FIXME                       |

Last known-good test case (AM243x): a small R5F test host that contains the `load_c_core()`
routine of the `empty_c` host, cut from that file (the example's own host was built, not run),
loaded all six PRU_ICSSG0 cores (PRU0, PRU1, RTU_PRU0, RTU_PRU1, TX_PRU0, TX_PRU1) in 3 boots
of 3 rounds, 54 loads in total; every load returned success and every core was read back halted at the
`__halt` (PC 0x7). In the same boots a bad IRAM address, an invalid core number and a null
handle each returned a failure and left the core disabled, and 7 data bytes from an odd source
address landed exactly with a zero pad byte after them. The same routine loaded a test image
with initialised globals, `const` tables and a string into PRU0, RTU_PRU0 and TX_PRU0 in 3 more boots:
every value read back correct, and `.bss` read 0, with the data RAM cleared first and with it filled
with 0xA5 first. The hardware was a LP-AM243 rev E1 (AM2434), R5FSS0-0 host, RAM loads
only. The versions are the ones in the table. CCS was not used for the build (command-line
`make`). PRU1 data values and gpio_toggle_c on its EVM were not run.

## Overview

The R5F host loads each core as in step 3 of the MCU+ SDK guide "Programmatically
Loading PRU C Applications from R5F Core": the data array (`<prefix>_1`, the
core's data RAM sections) after the code array (`<prefix>_0`), with the core held
in reset. The
linker command files place all data RAM sections in one GROUP at the start of
the core's data RAM partition, so initialised globals, `const` tables and
strings get their values, and `.bss` and the stack start at zero, without a
debugger.

For more information about using this example to write your own PRU firmware,
refer to
[Creating a New Project in the OpenPRU Repo](../../docs/open_pru_create_new_project.md).

## Steps to Run the Example

Refer to the **PRU Academy > PRU Getting Started Labs** for steps to build,
load, and debug PRU firmware.

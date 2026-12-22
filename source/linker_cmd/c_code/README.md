# Linker command files for C projects

These linker command files can be used as a starting point for PRU firmware that
is written in C, or mixed C and assembly.

## More information

For training on how to customize the linker.cmd file for your project, refer to
your processor's PRU Academy > Getting Started Labs > Lab 2: How to Write PRU
Firmware.

## Loading C firmware from an MCU+ core

`hexpru --array` (`pru_rules.mak`) writes `<prefix>_0` (code, PAGE 0) and
`<prefix>_1` (data RAM, PAGE 1). These files put every data RAM section in one
`GROUP` at the start of the core's data RAM partition and give the
uninitialised ones `fill = 0`. So `<prefix>_1` always exists, starts at the
partition start and also zeroes `.stack` and `.bss`:

| Core | `<prefix>_1` starts at |
| ---- | ---------------------- |
| PRU0, PRU1 | offset 0x0 of the core's own data RAM |
| RTU_PRU0, RTU_PRU1 (ICSSG) | offset 0x1000 of the slice's data RAM |
| TX_PRU0, TX_PRU1 (ICSSG) | offset 0x1800 of the slice's data RAM |

Load both arrays as in step 3 of the MCU+ SDK guide "Programmatically Loading PRU C
Applications from R5F Core" (see `examples/empty_c`: it writes the data array at the
table offset above). Use `PRUICSS_IRAM_RTU_PRU(slice)`, `PRUICSS_IRAM_TX_PRU(slice)` and
`PRUICSS_DATARAM(slice)` with a slice of 0 or 1, not the core number. `PRUICSS_loadFirmware()` alone writes
only the code, and the program then reads every initialised global as zero.

Keep the GROUP first in the partition if you edit these files. Data placed in
shared RAM (PAGE 2, `<prefix>_2`) is not covered.

## Common modifications

The Linux RPMsg echo examples under `examples/rpmsg_echo_linux/firmware/`
show how OpenPRU projects add Linux-specific INTC map and resource table
sections to PRU linker command files.

### Add the INTC map (Linux only)

The INTC map is used in order to allow the Linux PRU remoteproc driver to
configure the PRU's interrupt controller (INTC) during initialization.

1. Add the INTC map file to the project. Use this file as a template:
   `examples/rpmsg_echo_linux/firmware/<board>/<core>/ti-pru-cgt/intc_map.h`

2. Include the INTC map file in the main.c file.

```
#include "intc_map_0.h"
```

3. Add the INTC map structure to the linker command file. Reference
   `examples/rpmsg_echo_linux/firmware/<board>/<core>/ti-pru-cgt/linker.cmd`

```
/* Specify the sections allocation into memory */
SECTIONS {

  ...

  .pru_irq_map (COPY) :
  {
          *(.pru_irq_map)
  }
}
```

### Add a resource table (Linux only)

The resource table is used to pass information between the PRU and the Linux
PRU remoteproc driver while the remoteproc driver is initializing the PRU core.
A resource table is only needed if the PRU core uses the RPMsg inter-processor
communication protocol (IPC) to communicate with Linux. If RPMsg is not used,
then a resource table is not needed.

1. Add a resource table file to the project. Use this file as a template:
   `source/include/linux/resource_table.h`

2. Include the resource table in the main.c file:

```
#include "resource_table.h"
```

3. Add the resource table to the linker command file. Reference
   `examples/rpmsg_echo_linux/firmware/<board>/<core>/ti-pru-cgt/linker.cmd`

For example, on AM64x RTU1:
```
 /* Ensure resource_table section is aligned on 8-byte address for
   ARMv8 (64-bit) kernel */
.resource_table : ALIGN (8) >  RTU1_DMEM_1, PAGE 1
```

4. The resource table includes rsc_types.h. Add the include path for rsc_types.h
   so that the compiler can find the header file. Path is:
   open-pru/source/include/linux/

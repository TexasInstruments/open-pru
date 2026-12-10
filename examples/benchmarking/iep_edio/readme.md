# IEP EDIO Project

## Introduction

This example acts as a getting started point for PRU firmware development in
assembly.

## Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

## Validated HW & SW

Not yet tested on hardware. `[UNCERTAIN]` Every open hardware question is a
FIXME in the code (see Action items below).

| Processor | Hardware   | Software                   |
| --------- | ---------- | -------------------------- |
| AM243x    | FIXME      | FIXME                      |
| AM64x     | FIXME      | FIXME                      |

Built and linted only, on this machine: `make -s pru` passes for
`DEVICE=am243x` and `DEVICE=am64x`, and `make -s` (MCU+ R5F build) passes.
`lint_pru.py --openpru firmware/main.asm`: 0 errors, 0 warnings.

## Overview

IEP EDIO benchmark. It measures the timing of EDIO pins as seen from a PRU
core. The same `firmware/main.asm` runs on PRU0 or PRU1. Only one core runs
the benchmark, selected by `BENCH_CORE` in `mcuplus/iep_edio_example.c`.

Measured windows (`[ASSUMPTION]` cycle counts are hand counts, see the macro
headers in `main.asm`):

- Output latency: PRU GPO vs. IEP0 EDIO `DATA_OUT` (paths C and D).
- Input latency: PRU GPI vs. IEP0 EDIO `DATA_IN_RAW` (paths B and D).
- EDIO swap turnaround (`S_fwd`, `S_back`).
- Register cost of `sbco` to `DATA_OUT` and `lbco` from `DATA_IN_RAW`.

For more information about using this example to write your own PRU firmware,
refer to
[Creating a New Project in the OpenPRU Repo](../../docs/open_pru_create_new_project.md).

## Wiring (placeholder pins; see AI-4)

| Path | Driver                         | Receiver                    | Result        |
| ---- | ------------------------------ | --------------------------- | ------------- |
| A    | PRU GPO_A (bit 0)              | PRU GPI_A (bit 1)           | T_gpo + T_gpi |
| B    | PRU GPO_B (bit 2)              | EDIO 30 (input)             | T_gpo + T_edi |
| C    | EDIO 28 (output)               | PRU GPI_C (bit 3)           | T_edo + T_gpi |
| D    | EDIO 29 (output)               | EDIO 31 (input)             | T_edo + T_edi |

- C minus A = T_edo - T_gpo. B minus A = T_edi - T_gpi. `[ASSUMPTION]` this
  holds when each latency is the same on every path.
- Disconnect the loopback wires before bring-up mode (`BRINGUP 1`).
- Pinmux is set by hand in SysConfig. Do not edit `example.syscfg` from tools.
  The PRU core clock must be 333 MHz (`coreClk = 333333333`).

## Result layout

Results are in the local data RAM of the running core (`c24`, offset 0,
little-endian 32-bit words): RAM0 for PRU0, RAM1 for PRU1. Read them with the
CCS memory browser.

- Header (5 words): `magic` 0xED10BE0C, `version` 1, `samples` 1024,
  `output_update_mode`, `done` (1 when finished).
- 14 records of 6 words each: `min`, `max`, `sum_lo`, `sum_hi`, `n_ok`,
  `n_timeout`. Record order: CAL, A_rise, A_fall, B_rise, B_fall, C_rise,
  C_fall, D_rise, D_fall, S_fwd, S_back, COST_SBCO_DATA_OUT,
  COST_LBCO_DATA_IN_RAW, EDIO_POLL_PERIOD.

## Bring-up mode

Set `BRINGUP 1` in `firmware/main.asm`. The firmware then toggles outputs every
~1 s (`BRINGUP_SET` 0, 1, or 2) so a multimeter can check each pin. Pick the
set with `BRINGUP_SET`.

## Action items (open)

Each item is a `FIXME` in `firmware/main.asm` (or `mcuplus/iep_edio_example.c`).

- **AI-1** `SW_DATA_OUT_UP`: one write at init, or one per `DATA_OUT` write?
  `OUTPUT_UPDATE_MODE` 1 is used. Test modes 0 and 1 with bring-up.
- **AI-2** `DATA_OUT`/`DATA_IN_RAW` bits: [31:28] or [3:0]? The TRM is
  inconsistent (TRM 1103744). Benchmark uses [31:28].
- **AI-3** Per-pin direction through `DATA_OUT_EN` (BIDI_MODE note, TRM
  1103430). Paths B, D and swap test this.
- **AI-4** Pin assignments are placeholders until the customer names the EVM.
- **AI-5** CYCLECOUNT saturates at ~12.9 s at 333 MHz. Each case re-arms it.
- **AI-6** Check the CAL record on hardware. Expected constant.
- **AI-7** Set the PRU core clock to 333 MHz in SysConfig.
- **AI-8** The 1 s bring-up delay is a hand count. Check with a stopwatch.
- **AI-9** Pad pull setting for HiZ inputs during a swap.
- **AI-10** Confirm the PRU not selected by `BENCH_CORE` stays disabled.

Also open: `[UNCERTAIN]` the carry rule after `ADD` (used by `ADC` in
`m_acc`) and the signedness of `MIN`/`MAX`. Simulator run not done (see
Verification).

## Verification

- Lint and builds: see Validated HW & SW.
- Symmetry: PRU0 and PRU1 generated firmware arrays are identical (8043 bytes
  each, `firmware/am243x-evm/icss_g0_pru{0,1}_fw/ti-pru-cgt/generated/`).
- Simulator: not run. `[OBSERVED]` `perif/iep.py` in pru-simulator models
  IEP offsets only up to 0x100 (`IEP_COUNT_RESET_VAL_REG0 (not modelled;
  beyond IEP_SIZE)`). `[ASSUMPTION]` DIGIO (0x300) is therefore not modelled,
  so the EDIO paths cannot be checked there. A pass would prove nothing about
  the EDIO path.

## Steps to Run the Example

Refer to the **PRU Academy > PRU Getting Started Labs** for steps to build,
load, and debug PRU firmware.

# mirror_input Project

## Introduction

This example demonstrates how to mirror input signals to an output pin using the PRU-ICSS. The PRU firmware polls the EPWM input signal on every edge and samples the CMP input at that edge, mirroring it to the ICL output. Because CMP is only sampled once per EPWM edge, a CMP change between edges is not propagated until the next edge — this is an edge-sampled mirror, not a live mirror.

The trigger and data are not read atomically: the PRU polls for the new trigger level (`wbs`/`wbc`) and reads CMP on the following instruction (`qbbs`), 1–2 cycles (5–10 ns) after the physical trigger edge. Keep CMP stable around each EPWM edge — the truth table in Steps to Run is valid under that data-stability condition.

Here EPWM, CMP and ICL are names of external signals wired to the PRU GPIO pins (GPI2, GPI0, GPO1) — they are not the SoC's on-chip EPWM/CMPSS peripherals. The PRU sees them only as bits in `r31` (GPI) and drives `r30` (GPO).

Note on startup: the firmware enters the rising-edge wait (`wbs`) immediately after reset. If EPWM is already high at startup, that wait completes on the first cycle and CMP is sampled right away — the first sample does not wait for a rising edge. Hold EPWM low before starting the example if you want the first sample to follow a rising edge.

## Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

## Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware                  | Software                   |
| --------- | ------------------------- | -------------------------- |
| AM263Px   | LP-AM263P (board rev A, PROC171A) | MCU PLUS SDK 11.0.0.19, OpenPRU 2026.02.00, TI PRU CGT 2.3.3, TI ARM Clang 4.0.0 |

## Overview

For more information about using this example to write your own PRU firmware,
refer to
[Creating a New Project in the OpenPRU Repo](../../docs/open_pru_create_new_project.md).

## Timing Analysis

Timing budget for the EPWM-edge -> ICL mirror in `firmware/main.asm`,
measured on AM263Px hardware (PRU clock 200 MHz, 5 ns/cycle) with a Saleae
capture. 200 MHz is the max PRU frequency for AM263x per the
[PRU-ICSS Feature Comparison](https://www.ti.com/lit/sprac90) app note
(SPRAC90), "General Specifications > Max Frequency", AM263x column.

Note: all measurements below follow from the 200 MHz PRU clock, 5 ns/cycle

### Firmware source

The PRU firmware is in `firmware/main.asm`. It polls the EPWM edge with `wbs`/`wbc`, samples the CMP input with `qbbs`, and drives the ICL output with `set`/`clr`.

- `wbs` -- wait until the selected bit is set.
- `wbc` -- wait until the selected bit is clear.
- `wbs`/`wbc` re-execute in place every cycle until the polled bit matches, so
  they add no fixed cost of their own beyond however long the input takes to
  change -- the instruction that "completes" is whichever cycle the bit
  finally matches.
- `qbbs` tests one bit of `r31` (GPI) and branches if set.
- `set`/`clr` write the mirrored bit into `r30` (GPO).
- `zero &r0,124` only runs once at boot; it is not on the edge-to-output path.

### Edge-to-output path timing

The PRU is a single-issue, non-pipelined core: every instruction, taken
branch or not, executes in exactly 1 cycle. From the instant `wbs`/`wbc`
releases (EPWM edge seen) to the instant `r30` is written, the core executes:

1. `wbs`/`wbc` releases (the cycle the edge is sampled and matched)
2. `qbbs` (bit test + branch)
3. `set` or `clr` (GPO write)

That is 2 instructions after `wbs`/`wbc` releases (10 ns at 200 MHz). However,
`wbs`/`wbc` samples R31 once per cycle until the bit matches, so the edge
detection itself adds 0–5 ns of sampling jitter. The firmware term is therefore
10–15 ns, not a fixed value -- the mirror latency is data-dependent through the
sampling jitter, not constant.

This matches the Saleae capture below: of the total 30 ns delta between the
EPWM edge and the ICL output changing, 10–15 ns is the firmware path and the
remaining 15–20 ns is fixed hardware delay -- GPI pad/synchronizer input
latency plus GPO pad output latency, outside the PRU core entirely and not
reducible by firmware changes. This is an end-to-end propagation-delay
measurement, not a minimum-pulse-width sweep.

### Timing analysis for firmware loop bound and minimum pulse width

After `wbs`/`wbc` releases on one EPWM edge, the core still executes
`qbbs` -> `set`/`clr` -> `qba` (3 cycles = 15 ns at 200 MHz) before the
opposite wait (`wbc`/`wbs` at the other loop half) is armed. Edge-detection
sampling adds up to 1 more cycle (5 ns) of jitter, so the opposite wait is
armed at most 4 cycles = 20 ns after the previous edge was seen. Because
`wbs`/`wbc` sample R31 only while they execute, a trigger pulse shorter
than this bound can complete both of its edges before the opposite wait is
armed; the second edge is then never sampled and Q holds its previous value
until the next detected edge. This is a firmware instruction-count bound,
not a guaranteed pin-level limit, it is why the truth table in *Steps to Run the
Example* is stated for trigger pulses of at least 20 ns.

### Flow chart

![mirror_input firmware flow](images/flow_diagram_mirror_input.png)

Source: `images/mirror_input_flow.drawio` (editable at
[app.diagrams.net](https://app.diagrams.net)).

### Measured capture

- Top signal: EPWM input on GPI2
- Middle signal: CMP input on GPI0
- Bottom signal: latched output from GPO1

![30 ns delta between EPWM/CMP input and ICL mirror output](images/time_diff_between_signals.png)

The right-hand panel's `P0 -> Δ30 ns (33.22 MHz)` marker is the measured
edge-to-mirror delay described above.

## Steps to Run the Example

Build and load instructions (CCS import, building the pru0 and r5f projects, launching the
debug session and loading the `.out`) are covered by the PRU Getting Started Labs; the
steps below are specific to this example. Build the pru0 project first so the firmware
header is generated, then the r5f project `mirror_input_am263px-lp_r5fss0-0_freertos_ti-arm-clang`.

 1. Power on the AM263Px Launch Pad and start the example in debug mode (see the Getting
    Started Labs).

 Note: on the LP-AM263P the PRU signals are routed to the LaunchPad headers through the board's signal multiplexer, not connected directly. A TCA6416 IO expander (I2C address 0x20, connector LP-E2) sets the multiplexer's control lines — it does not carry the signals themselves. The example configures this routing automatically at startup via the SysConfig-generated board code: `CONFIG_IOEXP0` in `mcuplus/am263px-lp/r5fss0-0_freertos/example.syscfg` sets `PRU_MUX_SEL = 1`, `BP_MUX_SEL = 1` and `PRU_BP_MUX_EN = 1`, which connects the PRU signals to the header pins. If this routing setup fails, the PRU pins still toggle but the signals stay disconnected from the headers.

 2. Provide the EPWM signal to PR0_PRU0_GPIO2 (LaunchPad header pin J4.31) and the input signal to PR0_PRU0_GPIO0 (J4.33), probe PR0_PRU0_GPIO1 (J4.32) to check the mirror output. Keep CMP stable around each EPWM edge; the truth table below is valid under that condition:

| Trigger (EPWM on GPI2) | D (CMP on GPI0) | Q (mirror output on GPO1) |
| ---------------------- | --------------- | ------------------------- |
| rising edge            | H               | H                         |
| rising edge            | L               | L                         |
| falling edge           | H               | H                         |
| falling edge           | L               | L                         |

At each EPWM edge the PRU samples D and drives Q with it; between edges Q holds its last value. This holds when each trigger pulse is at least 20 ns wide (see the Timing Analysis for the firmware loop bound and why shorter pulses can be missed). Exception at startup: if the trigger is already high when the firmware starts, D is sampled immediately without waiting for a rising edge (see the Introduction).

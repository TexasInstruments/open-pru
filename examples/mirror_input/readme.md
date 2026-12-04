# mirror_input Project

## Introduction

This example demonstrates how to mirror input signals to an output pin using the PRU-ICSS. The PRU firmware polls the EPWM input signal on every edge and samples the CMP input at that edge, mirroring it to the ICL output. Because CMP is only sampled once per EPWM edge, a CMP change between edges is not propagated until the next edge — this is an edge-sampled mirror, not a live mirror. 

## Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

## Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware   | Software                   |
| --------- | ---------- | -------------------------- |
| AM263Px   | LP-AM263P  | MCU PLUS SDK 11.0.0.19, OpenPRU 2026.02.00, TI PRU CGT 2.3.3, TI ARM Clang 4.0.0 |

## Overview

For more information about using this example to write your own PRU firmware,
refer to
[Creating a New Project in the OpenPRU Repo](../../docs/open_pru_create_new_project.md).

## Timing Analysis

Worst-case timing budget for the EPWM-edge -> ICL mirror in `firmware/main.asm`,
measured on AM263Px hardware (PRU clock 200 MHz, 5 ns/cycle) with a Saleae
capture.

Note: all measurements below follow from the 200Mhz PRU clock, 5 ns/cycle

### Instructions used

```asm
main:
    zero &r0,124
high_pulse:
    wbs r31, EPWM_SIGNAL      ; poll: block until EPWM (GPI2) goes high
    qbbs bit_set0, r31,CMP_SIGNAL
bit_clear0:
    clr  r30, r30, ICL_SIGNAL
    qba  low_pulse
bit_set0:
    set  r30, r30, ICL_SIGNAL

low_pulse:
    wbc r31, EPWM_SIGNAL      ; poll: block until EPWM (GPI2) goes low
    qbbs bit_set1, r31,CMP_SIGNAL
bit_clear1:
    clr  r30, r30, ICL_SIGNAL
    qba  high_pulse
bit_set1:
    set  r30, r30, ICL_SIGNAL
    qba high_pulse
```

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

At the measured 200 MHz PRU clock:


This matches the Saleae capture below: of the total 30 ns delta between the
EPWM edge and the ICL output changing, 10–15 ns is the firmware path and the
remaining 15–20 ns is fixed hardware delay -- GPI pad/synchronizer input
latency plus GPO pad output latency, outside the PRU core entirely and not
reducible by firmware changes.

Firmware (10–15 ns @200MHz): 10-15 ns
GPI->GPO hardware delay   : 15-20 ns  (remainder, not controllable in software)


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

 1. Open CCS and import the mirror input example (open-pru\examples\mirror_input) from the Open-pru repo. Make sure to import projects corresponding to r5fss0-0, icss_m0_pru0.

 2. Build the pru0 projects first. This ensures that the header files with the binary for pru0 is generated.

 3. Now build the project mirror_input_am263px-lp_r5fss0-0_freertos_ti-arm-clang (Here after will be called r5f project).

 4. Power on the AM263Px Launch Pad. It is recommended to go through the "Getting started" section of MCU + SDK if this is your first time working on the launchpad.
 
 5. Set up Target configuration window from View>>Target Configuration. Then launch any project target configuration by right clicking on the AM263Px.ccxml file and selecting "launch selected configuration"

 6. From the debug window, select the r5f project and load the corresponding .out file and then press the "Resume" button to start the example in debug mode. 
  
 7. Provide the EPWM signal to PR0_PRU0_GPIO2 and the input signal to PR0_PRU0_GPIO0, probe PR0_PRU0_GPIO1 to check the mirror output according to the following truth table:

![Truth table for the code logic](images/truth_table.png) 

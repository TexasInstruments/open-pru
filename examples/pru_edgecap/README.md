# PRU Edge Capture

## Introduction

RTU_PRU0 logs every edge of a pad that PRU0 drives, with a 5 ns cycle stamp
(one PRU cycle at 200 MHz). The R5F host checks the logged widths and periods
against the generator's cycle model: it counts the widths that differ from the
model and the periods more than 1 cycle off it, and prints both counts. Nothing
is wired to the pad: its input buffer reads back what PRU0 drives.

Compared with `logic_scope`: that example samples 8 inputs every cycle into a
trace buffer. This one polls one input every 2 cycles and stores only edges, so
memory use follows the number of edges, not the capture time.

## Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

Tested on am243x (LP-AM243) only. am64x has the same PRU_ICSSG cores and
should port (not tried). am261x, am263px, am263x and am62x have no RTU_PRU
core.

## Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware    | Software |
| --------- | ----------- | -------- |
| AM243x    | LP-AM243 rev E1 | MCU+ SDK 12.01.00.33, ti-cgt-pru 2.3.3, TI Arm Clang 4.0.4.LTS, SysConfig 1.27.0, CCS 21.0.1, open-pru main a5cceee |

## Overview

| Core | Source | Job |
| ---- | ------ | --- |
| PRU0 (ICSSG0) | `firmware/pru0_gen/gen.asm` | drives R30 bit 16 with pulses of 2n+2 cycles, one every 2n+2g+6 cycles |
| RTU_PRU0 (ICSSG0) | `firmware/rtu_pru0_cap/cap.asm` | polls R31 bit 16 every 2 cycles, writes (stamp, level) per edge to shared RAM at 0x18000 |
| R5F (FreeRTOS) | `mcuplus/pru_edgecap_example.c` | loads both cores, runs one control and three measured runs, checks every PRUICSS call, prints `EDGECAP` lines and a PASS or FAIL for each run |

Pin routing is set in `mcuplus/am243x-lp/r5fss0-0_freertos/example.syscfg`:
pad PRG0_PRU0_GPO16 for PRU_ICSSG0_PRU0 GPO16, input buffer on (`rx`), no pull.
With the input buffer off no edge is seen. Check the pad against your board's
schematic before connecting anything to it.

## Steps to Run the Example

1. Build the PRU firmware, then the R5F project.
2. Load `pru_edgecap.release.out` on the R5F and open its console.
3. Expected output:
   - `ctl_no_generator gen_done=0 events=0` (RTU_PRU0 runs, PRU0 does not, so
     the pad is idle; any event here is reported as a failure)
   - three runs of 10 rows, 100 pulses per row; each run ends
     `events=2000 rows_complete=10/10 skipped=0 widths_off=0 periods_off=0 leftover=0 => PASS`
   - `EDGECAP END problems=0`

If a PRUICSS call fails, or RTU_PRU0 never writes its `RUN!` marker to shared
RAM, the host prints `EDGECAP FAIL` with the step, then `EDGECAP STOPPED`.

## Results

LP-AM243 rev E1, 3 image loads of 3 runs, 100 pulses per width per run.

| What | Result |
| ---- | ------ |
| Pulses caught | 900 of 900 at 4 cycles (20 ns) |
| Width read back | exact from 20 to 10,000 cycles (100 ns to 50 us), 900 of 900 each |
| Pulses of 4, 6, 8 cycles | all log as 10 cycles (8-cycle handler plus one poll) |
| Rise-to-rise period | -1 to +1 cycles against the model, 8,910 of 8,910 intervals (`periods_off=0`: none more than 1 cycle off) |

Not measured: pad voltage and rise time, repeat rates above one pulse per
1,000 cycles.

## Timing notes

- `K` in `cap.asm` (8 cycles per edge handler) was set by measurement. Counting
  cycles gives the same 8: six instructions at one cycle each, plus 2 more for
  the 8-byte `sbbo`. A different store sequence needs `K` checked again.
- The falling handler has one more instruction (`qba CAP_LOW_POLL`) and adds `K+1`.
  With `K` in both, periods read 1 cycle short.
- The stamp is a software count. If the R5F reads PRU shared RAM during a
  capture, an event store can wait about 2 cycles and the next width reads 2
  short (70,000 widths: 0 short with the host asleep, 13 polling every 10 us,
  17 polling back to back). This host sleeps through the capture.
- `CAP_LOW_POLL`, `CAP_HIGH_POLL` and the generator's `GEN_WAIT` loop are unbounded on purpose; the
  cores run until the host disables them.

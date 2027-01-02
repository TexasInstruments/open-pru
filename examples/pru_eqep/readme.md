# PRU EQEP Project

## Introduction

This example implements an eQEP (quadrature encoder) peripheral on the six PRU cores of ICSSG0 (AM243x-LP), supporting up to six channels (five when `TEST_Z_PULSE` is defined, see section 8d). The PRU firmware emulates hardware eQEP functionality for incremental encoders — position counting, direction detection, speed calculation, and phase-error detection — and publishes results to PRU DMEM, which the R5F application polls. It is a software alternative to the hardware eQEP peripheral.

## Overview

The PRU EQEP project targets AM243x-LP devices and uses RTU_PRU, PRU, and TX_PRU cores to process A/B quadrature signals. Each channel implements edge detection with timestamp capture, LUT-based quadrature decoding, and a wrap-around position counter with build-time-configurable QPOSMAX (see section 8b). Firmware publishes position, speed, direction, and phase-error counters to PRU DMEM, which the R5F application reads. Capabilities include multi-channel simultaneous operation, phase-error and pulse-loss detection, and support for both simulated ePWM sources and real physical encoders.

## 1. Testing Done

Bench-validated against a real hardware eQEP peripheral (AM263x-LP, `eqep_position_speed` example) and a physical incremental encoder. Summary:

| Area | Coverage |
|---|---|
| Multi-channel operation | 3-channel and full 6-channel simultaneous operation, confirming correct GPI byte wiring (`r31.b0`/`r31.b1`) across all core types (RTU_PRU, PRU, TX_PRU) |
| Position accuracy | A real physical encoder wired to both the PRU firmware and the AM263x-LP's hardware eQEP0 at the same time shows matching position counts on both — PRU `QPOS` and hardware `QPOSCNT` agree for the same edge stream |
| Direction correctness | Verified with a real physical encoder (forward/reverse) and with a deterministic forward-N/reverse-N pulse sequence — `QPOS` returns exactly to its starting value |
| Mixed concurrent sources | 3 channels driven from an ePWM-based signal source, 3 from a real encoder, running at once — confirms cross-channel independence |
| Phase-error detection | Negative test: A and B tied to the same physical signal, forcing every transition through the diagonal/invalid states — counter increments, flag sets, and clears correctly with no false positives on a subsequent normal run |
| Speed calculation | Swept across 1 kHz – 500 kHz — see "Parameter Ranges Tested" below |
| `QPOS` wraparound | Bench-tested with `QPOSMAX` = 3999: `QPOS` wraps correctly from 3999 to 0 in the forward direction and from 0 to 3999 in the reverse direction |
| Pulse-loss detection | **Not bench-tested** — a real pulse-loss condition was hard to produce on hardware. Verified in the PRU simulator only (see section 8c) |
| Z (index) marker and PCEF | Bench-tested on Ch0-4 with Z (1000-line encoder, Z idle-high/active-low), reverse-first lock then forward markers, both directions; PCEF set on deliberate A disconnect. Simulator-tested on PRU0. See section 8d "Validation status" |


## 2. Parameter Ranges Tested

| Parameter | Range Tested | Result | Comments |
|---|---|---|---|
| A/B signal frequency | 1 kHz – 500 kHz | PASS | Position and speed both correct |
| Channel count | 1, 3, 6 simultaneous | PASS | |
| Encoder source type | ePWM-simulated (AM263x-LP) and real physical encoder | PASS | Also tested mixed (3+3) |

**Practical floor note:** 1 kHz was the lowest frequency reachable with the ePWM test rig used, not a floor imposed by the PRU/R5F design. True near-stall behavior (approaching the ~14.3s PRU cycle-counter saturation window) has not been separately exercised.

<figure>
<img src="images/A_B_signal.png" alt="Saleae capture of 50kHz A/B quadrature signals at 90° phase difference" width="900">
<figcaption>Saleae logic-analyzer capture — 50 kHz A (white) and B (orange) signals at 90° phase difference, 50.02% duty cycle</figcaption>
</figure>

## 3. Connection Details

Bench setup used for validation (see "Testing Done" above).

<figure>
<img src="images/EQEP.jpg" alt="pru_eqep bench setup" width="900">
<figcaption>Ch0 encoder bench setup — AM243x-LP wired to a physical incremental encoder</figcaption>
</figure>

**This photo shows a single channel (Ch0) connection only** — one encoder wired to Ch0's A/B pins on the AM243x-LP, not the full 6-channel setup. See sections 3a/3b below for how additional channels are wired, and section 6 for the full per-channel pin table.

### 3a. AM263x-LP (ePWM signal source) → AM243x-LP (device under test)

The AM263x-LP's ePWM output is a single A/B pair, **fanned out** to every channel under ePWM test — not a separate point-to-point pair per channel. All destination pins below carry the same physical A/B signal.

| Signal | AM263x-LP header pin | AM243x-LP header pin | Destination channel |
|---|---|---|---|
| A | J4.11 | J4.8 | Ch0 (RTU_PRU0) |
| A | J4.11 | J4.10 | Ch1 (PRU0) |
| A | J4.11 | J2.4 | Ch2 (TX_PRU0) |
| B | J8.59 | J4.9 | Ch0 (RTU_PRU0) |
| B | J8.59 | J2.2 | Ch1 (PRU0) |
| B | J8.59 | J2.8 | Ch2 (TX_PRU0) |

If only testing a subset of channels (e.g. single-channel sweep tests), wire J4.11/J8.59 to only that channel's A/B pins from the pin table in section 6 — the fan-out above reflects the full 3-channel ePWM test, not a requirement to always wire all three.

### 3b. Physical Incremental Encoder → AM243x-LP

Used for direction-correctness and mixed-source tests (Ch3-5 in the mixed-source test). Wire the encoder's A/B outputs directly to the target channel's header pins from section 6 — e.g. for Ch3 (RTU_PRU1): encoder A → J2.10, encoder B → J7.7.

The photo above shows this pattern for Ch0 (RTU_PRU0): encoder A → AM243x-LP J4.8 (`PRG0_PRU0_GPO0`), encoder B → J4.9 (`PRG0_PRU0_GPO1`) — see section 6 for the full per-channel pin table.

### 3c. Other Bench Connections

| Component | Role | Connection |
|---|---|---|
| Saleae logic analyzer | Independent edge-count ground truth for PRU/hardware-eQEP position counts | Probed on the same A/B header pins as the channel under test (section 6) |
| Host PC | Debug console / CCS debug session | USB to AM243x-LP UART0 and JTAG/XDS for CCS |

**Multiple simultaneous sources:** in the mixed-source test, both sources were connected at once to different channel groups — Ch0-2 fanned out from the AM263x-LP ePWM pair (3a), Ch3-5 from the physical encoder (3b) — with no shared wiring between the two source types.

To wire a different channel or source, find the target channel's A/B header pins in section 6 and run a wire from your source's A/B outputs to those pins. No additional configuration is needed on the AM243x-LP side beyond the physical connection — `example.syscfg`/`memory.inc` already define which GPI (and therefore which header pin) each channel listens on. To change which physical pin a channel uses (not just which source drives it), see "Changing A/B/Z Pin Assignments" in the Configuration Guide instead.

## 4. System Block Diagram

<figure>
<img src="images/system_block_diagram.jpg" alt="pru_eqep system block diagram" width="900">
<figcaption>System block diagram — encoder signal sources, AM243x-LP ICSSG0 (6 PRU cores, DMEM0/DMEM1), R5F application, UART, host PC</figcaption>
</figure>

Notes:
- TX_PRU0/TX_PRU1 cannot access DMEM directly — `ABZ_enable_load_share_mode()` (R5F init) lets them share their slice's PRU DATARAM (dotted lines above).
- Each channel's encoder is shown independently — nothing prevents wiring multiple channels to the same physical encoder, or using different source types (ePWM-simulated, real encoder) per channel, as covered in "Testing Done" and "Connection Details" above; this diagram shows the logical per-channel signal path, not a specific bench configuration.

## 5. Flow Diagrams

### 5a. PRU Firmware Flow (`firmware/main.asm`, identical on all 6 cores)

<figure>
<img src="images/PRU_firmware_flow.jpg" alt="pru_eqep PRU firmware flow" width="900">
<figcaption>PRU firmware flow — edge detection, timestamp capture, LUT lookup, QPOS/phase-error update (main.asm)</figcaption>
</figure>

Note: the firmware does not raise any interrupt. It only publishes the timestamp ring buffer, write pointer, `QPOS`, last direction and phase-error counter to DMEM, and the R5F application polls them (see 5b). When `Z_PULSE_ENABLE` is 1, it also publishes the Z latch, the Z marker counter (`Z_CNT`) and the PCEF counter at each index marker (section 8d).

### 5b. R5F Application Flow (`mcuplus/pru_eqep_example.c`, polling mode)

<figure>
<img src="images/r5f_application_flow.jpg" alt="pru_eqep R5F application flow" width="900">
<figcaption>R5F application flow — init, LUT write, startup sync, polling loop (pru_eqep_example.c)</figcaption>
</figure>

Note: phase-error and position/direction reads happen every pass, unconditionally — only the speed calculation is gated by `EQEP_EDGE_THRESHOLD`. There are no ISRs anywhere in this flow; the example runs in polling mode only.

## 6. PRU Pins / Jumper Header Pins Used

GPI numbers below are **slice-local absolute** values (0-19 within each PRU slice — see `firmware/main.asm`'s `cur_sample` byte selection: RTU_PRU0/PRU0/TX_PRU0 all read `r31.b0` on the PRU0 slice, so their GPI numbers land directly in the `A_SIGNAL_GPI`/`B_SIGNAL_GPI` constants in `memory.inc`; RTU_PRU1 reads its slice's `r31.b0` while PRU1/TX_PRU1 read `r31.b1`, so their `memory.inc` constants are byte1-relative and the `-8` in `memory.inc` converts back to the slice-absolute GPI number used here and in `example.syscfg`).

| Channel | Core | Signal | GPI # (slice-absolute) | PRU net name (`example.syscfg`) | LaunchPad header pin |
|---|---|---|---|---|---|
| 0 | RTU_PRU0 | A | GPI0 | PRG0_PRU0_GPO0 | J4.8 |
| 0 | RTU_PRU0 | B | GPI1 | PRG0_PRU0_GPO1 | J4.9 |
| 1 | PRU0 | A | GPI2 | PRG0_PRU0_GPO2 | J4.10 |
| 1 | PRU0 | B | GPI3 | PRG0_PRU0_GPO3 | J2.2 |
| 2 | TX_PRU0 | A | GPI4 | PRG0_PRU0_GPO4 | J2.4 |
| 2 | TX_PRU0 | B | GPI5 | PRG0_PRU0_GPO5 | J2.8 |
| 3 | RTU_PRU1 | A | GPI0 | PRG0_PRU1_GPO0 | J2.10 |
| 3 | RTU_PRU1 | B | GPI1 | PRG0_PRU1_GPO1 | J7.7 |
| 4 | PRU1 | A | GPI11 | PRG0_PRU1_GPO11 | J7.10 |
| 4 | PRU1 | B | GPI12 | PRG0_PRU1_GPO12 | J8.9 |
| 5 | TX_PRU1 | A | GPI13 | PRG0_PRU1_GPO13 | J8.10 |
| 5 | TX_PRU1 | B | GPI15 | PRG0_PRU1_GPO15 | J6.2 |

Z (index) pins are optional and only used when `Z_PULSE_ENABLE` is 1 (section 8d). The Z GPI for each core is `Z_SIGNAL_GPI` in `firmware/include/memory.inc`:

| Channel | Core | Signal | GPI # (slice-absolute) | PRU net name (`example.syscfg`) | LaunchPad header pin |
|---|---|---|---|---|---|
| 0, 1, 2 | RTU_PRU0 / PRU0 / TX_PRU0 | Z (shared) | GPI6 | PRG0_PRU0_GPO6 | J5.8 |
| 3 | RTU_PRU1 | Z | GPI2 | PRG0_PRU1_GPO2 | J7.8 |
| 4 | PRU1 | Z | GPI13 | PRG0_PRU1_GPO13 | J8.10 |

**Ch0-2 share one index input:** RTU_PRU0, PRU0 and TX_PRU0 all read `r31.b0` on the PRU0 slice, and Z_SIGNAL_GPI = 6 for all three, so a single Z signal wired to **J5.8** serves all three channels at once (each channel locks its own marker independently). Ch5 (TX_PRU1) has no Z pin in this configuration.

**Channel-count note with Z enabled:** each core samples a single GPI byte of `r31` (`r31.b0` = GPI0-7, `r31.b1` = GPI8-15 — see `cur_sample` in `firmware/include/memory.inc`), and A, B and Z for one channel must all live in that same byte. The number of active channels is set by the host switch `TEST_Z_PULSE` in `mcuplus/pru_eqep_example.c`, not by the firmware switch alone (see the two-switch rule in section 8d).

- **`TEST_Z_PULSE` not defined:** `NUM_CHANNELS` is 6; TX_PRU1 (Ch5) is loaded and its A/B pins are used as in the table above.
- **`TEST_Z_PULSE` defined:** `NUM_CHANNELS` is 5 (Ch0-Ch4); TX_PRU1 is not loaded, which frees GPI13 for channel 4's (PRU1) Z input (see the Z table above). With Z on and `TEST_Z_PULSE` off, TX_PRU1's A input is also GPI13, so Ch5 would count Ch4's Z edges as A edges — do not run that combination (section 8d).

Ch5 is printed as `n/a` in the once-per-second status when `TEST_Z_PULSE` is defined. To get Z on all 6 channels, either re-pin a channel's A/B/Z into another GPI byte (change `cur_sample` byte selection plus `A_SIGNAL_GPI`/`B_SIGNAL_GPI`/`Z_SIGNAL_GPI`/`A_B_Z_GPI_mask` in `memory.inc` and the matching mux in `example.syscfg`), or use a board with more PRU GPI header pins such as the **AM243x-EVM**.

## 7. Debug Tips

- **Check `PhaseErr` first if position looks wrong.** Phase error is detected when A and B transition simultaneously — the LUT lookup returns `3` (diagonal/invalid state), increments `PHASE_ERR_CNT` in DMEM1, and skips the QPOS update for that edge. The R5F polling loop compares `PHASE_ERR_CNT` against its last-seen value each pass; if it moved, `phase_error_flag` is set (sticky) and logged as `PhaseErr: Ch0=... Ch5=...` in the 1-second status. A set flag means real edges are being lost or misread — check wiring/noise on that channel's A/B lines. To clear the flag once the root cause is fixed, call `EQEP_PRU_clearPhaseErrorFlag(channel)` — this zeroes only the R5F-local flag and never touches DMEM1 or the PRU-side `PHASE_ERR_CNT` (PRU owns that counter; R5F only reads it).
- **`QPOS` lags the ring buffer by one edge.** The firmware publishes the timestamp/write-pointer for the current edge before updating `QPOS` for it — expected, not a bug, if `QPOS` looks one edge behind the buffer in a memory dump.
- **Speed reads 0 or garbage after ~55ms of silence on a channel.** `delta_t` comes from a 24-bit-masked timestamp that wraps every ~55ms at 300 MHz; no divide-by-zero guard is in place yet. This is a known gap, not new.
- **Direction flips unexpectedly.** Direction comes straight from firmware's `LAST_DIR_OFFSET` (`1`=increment, `2`=decrement), published on every processed edge — not inferred from a `QPOSCOUNT` diff on the R5F side. If you see a wrong direction reading, check that `last_dir_base` is wired to the correct per-channel `LAST_DIR_OFFSET` before suspecting anything else.
- **A channel shows no activity at all.** Confirm `A_B_Z_GPI_mask`/`A_SIGNAL_GPI`/`B_SIGNAL_GPI` in `memory.inc` match the actual pin wiring and the `example.syscfg` mux assignment — the two must agree (see "Changing A/B/Z Pin Assignments").
- **Check the raw A/B input directly on `r31` before suspecting firmware logic.** Each PRU core's live GPI state is `r31` — halt the core in a CCS debug session (Registers view or `r31` in the Watch window) and confirm the bits toggle as the encoder is rotated by hand:
  - RTU_PRU0/PRU0/TX_PRU0 (Ch0/1/2) all read `r31.b0`; RTU_PRU1 (Ch3) reads its slice's `r31.b0`; PRU1/TX_PRU1 (Ch4/Ch5) read `r31.b1`. Use each core's `A_B_Z_GPI_mask` from `memory.inc` to know which bits are that channel's A/B.
  - If `r31` never changes while the encoder is turning, the problem is upstream of the firmware (wiring, `example.syscfg` pinmux, or a dead encoder).
  - If `r31` toggles correctly but `QPOS`/`write_ptr_offset` in DMEM1 don't move, the input path is fine and the bug is in the firmware's edge-detect/LUT logic.
- **TX_PRU channels (Ch2/Ch5) behave oddly right after boot.** TX_PRU cores can't access DMEM directly — confirm `ABZ_enable_load_share_mode()` ran for that slice; without it, TX_PRU0/1 can't reach PRU DATARAM at all.
- **Use the CCS Memory Browser on DMEM1** (`0x00`–`0x14` write pointers, `0x1C`–`0x30` QPOS, `0x34`–`0x48` phase-error counters, `0x64`–`0x78` last-direction, `0x4C`–`0x60` Z marker counter `Z_CNT`, `0x94`–`0xA8` Z latch, `0xC4`–`0xD8` PCEF counter (u32 per channel), `0xF0` LUT) to see raw per-channel state. The range `0xAC`–`0xC0` is unused (it was the old Z flag area).

## 8. Configuration Guide

How to change commonly-adjusted parameters in this firmware/application. Each subsection below is a self-contained worked example.

### 8a. Changing A/B/Z Pin Assignments

1. Update `A_SIGNAL_GPI`, `B_SIGNAL_GPI`, `Z_SIGNAL_GPI`, and `A_B_Z_GPI_mask` in `firmware/include/memory.inc`, in that core's `.if $isdefed(...)` block.
2. Update the corresponding GPI pin's mux assignment in `example.syscfg` (`PruGPIO[...].PRU_ICSSG0_PRU.GPIx`) — see the pin table in section 6 for current net-name mappings.
3. Rebuild the firmware project for that core and the R5F project. Both `memory.inc` and `example.syscfg` must agree — a mismatch here silently wires the firmware to the wrong physical pin.

For this example, each core type reads a fixed byte of `r31` — RTU_PRU0, PRU0, TX_PRU0, and RTU_PRU1 read `r31.b0` (GPIs 0–7); PRU1 and TX_PRU1 read `r31.b1` (GPIs 8–15). That byte split is hardware-fixed, not configurable.

- **Z disabled (`Z_PULSE_ENABLE = 0`):** A and B must both be in that byte (`A_B_ONLY_mask` covers A and B bits only; Z is masked out and never wakes the loop).
- **Z enabled (`Z_PULSE_ENABLE = 1`):** A, B, and Z must all be in that same byte (`A_B_Z_GPI_mask` covers A, B, and Z bits).

Note: TX_PRU1's `Z_SIGNAL_GPI` setting does not matter in practice — TX_PRU1 (Ch5) is not loaded when Z mode is enabled (`TEST_Z_PULSE` defined), so its Z pin is never sampled.

### 8b. Configuring Position Counter Wraparound (QPOSMAX / Pulses-Per-Revolution)

`QPOS` (the PRU's free-running position register) is bounded to `[0, QPOSMAX]` instead of wrapping across the full 32-bit range. On increment past `QPOSMAX`, `QPOS` reloads to `0`; on decrement below `0`, `QPOS` reloads to `QPOSMAX`. This mirrors real hardware eQEP's `QPOSMAX` bound (SPRU790D) and needs to match your encoder's pulses-per-revolution (PPR), not the default test value.

`QPOSMAX` is a single build-time constant in `firmware/include/macros.inc`:

```asm
; Position counter maximum value (QPPR * 4 - 1)
QPOSMAX .set 3999
```

`3999` is `1000 × 4 − 1`, for a 1000 PPR encoder in ×4 quadrature decoding (4 counts per line). To match a different encoder, set `QPOSMAX = (PPR × 4) − 1`.

1. Edit `QPOSMAX` in `firmware/include/macros.inc` to `(your encoder's PPR × 4) − 1`. If the Z (index) test is used (section 8d), set `QPOSMAX_HOST` in `mcuplus/pru_eqep_example.c` to the same value.
2. Rebuild the firmware project and then the R5F project for the target core(s) — `QPOSMAX` is a firmware compile-time constant, so a rebuild+reflash is required.

**Not runtime-configurable** — `QPOSMAX` is a per-build constant (`firmware/include/macros.inc`), shared identically across all 6 cores/channels. The host cannot change it via shared memory (it is loaded into a PRU register from the compile-time constant at boot; the DMEM1 field is never read back).

### 8c. Enabling the pulse-loss detection test

**Both of the following switches must be set for this test.** They are independent, and nothing warns at build time if only one is set:

1. In `mcuplus/pru_eqep_example.c`, change `/* #define TEST_PULSE_LOSS */` to `#define TEST_PULSE_LOSS` (remove the surrounding `/*` and `*/`) to enable pulse loss detection (disabled by default)
2. Set `PULSE_LOSS_DETECTION` to 1 in `firmware/include/macros.inc` to enable the firmware pulse-loss detection via detecting reverse edges (disabled by default)

If only `TEST_PULSE_LOSS` is set, the firmware never counts reverse edges, so the 2, 6, 10, ... pulse-loss cases are silently missed and `pulse_loss_flag` stays 0 (only the phase-error cases are still reported through `phase_error_flag`). If only `PULSE_LOSS_DETECTION` is set, the firmware counts reverse edges but the R5F never reads the counter. Rebuild and reflash both the firmware and the R5F project after changing either switch.

**Mutually exclusive with Z (index) support:** `PULSE_LOSS_DETECTION` and `Z_PULSE_ENABLE` cannot both be 1 — both act on reverse (decrement) edges, so enabling both would misreport them. The full rule, including the host-side guard, is in section 8d. Enable one or the other, not both.

So during this test, if either `pulse_loss_flag` or `phase_error_flag` is set while the A/B signal is valid, there is a pulse loss on that channel.

**Notes:**
1. This test assumes that the fixed direction is forward (+1). Any reverse edge is counted as a pulse loss, so encoder vibration or dither at standstill (one step back and forth, with no pulse actually lost) also increments the pulse-loss counter and sets `pulse_loss_flag`
2. Enabling the test adds 6 cycles in the worst case when a reverse edge is actually detected to the firmware cycle budget 
3. The Z input is masked out of the A/B decode when `Z_PULSE_ENABLE` is 0 (`A_B_ONLY_mask` in `firmware/include/memory.inc`), so Z edges do not add phase errors or touch `QPOS`/`LAST_DIR`. Earlier firmware counted Z toggling while A/B is `01` or `10` as two phase errors, so `phase_error_flag` could be set without any lost pulse; this no longer happens, and the change only affects hardware with Z wired. With `Z_PULSE_ENABLE` set to 1, Z-only edges add no timestamp ring entry and still do not change `QPOS` or the phase error count (section 8d).

Assuming the A/B pulses move in a fixed forward direction, quadrature A/B signals can only change in one of two fixed sequences:

Forward: 00 → 10 → 11 → 01 → 00 → ...
Reverse: 00 → 01 → 11 → 10 → 00 → ...
If the encoder is running forward and an edge gets missed, the state machine skips a step. Skipping a step lands on a state that is either:

Diagonal (e.g. 00 → 11) — invalid for either direction — flagged as a phase error.
A valid reverse step — looks exactly like the encoder went backward — shows up as direction = decrement.
The same state it started from — no transition at all, invisible.
So: if you know the encoder should only move forward, any phase error or any decrement direction means a pulse was lost.

Use `EQEP_PRU_clearPulseLossFlag(channel)` in `mcuplus/pru_eqep_example.c` to clear the pulse-loss flag for the corresponding channel

#### What it catches and what it misses

| Count of pulses lost | What the loss looks like | Direction and error determination |
|---|---|---|
| 1, 5, 9, ... | Diagonal transition | Phase error |
| 2, 6, 10, ... | Looks like a reverse step | Direction = decrement |
| 3, 7, 11, ... | Same state | Not detected |
| 4, 8, 12, ... | Normal forward behavior | Not detected |

Losing 3, 7, 11, ... pulses brings the A/B signals back to the same state machine state, and losing 4, 8, 12, ... pulses looks like normal forward motion — there's nothing left to detect. This is a fundamental limitation of quadrature encoding. A Z (index) pulse can close part of this gap: with `Z_PULSE_ENABLE` set to 1 (section 8d), the `QPOS` latched at each index marker is checked against its expected value and the `PCEF` counter is incremented on a mismatch (section 8d).

Pulse loss leaves QPOS short. For N lost pulses in forward motion:

| N mod 4 | Phase errors | Reverse edges counted | QPOS short by |
|---|---|---|---|
| 1 (1, 5, 9, ...) | 1 | 0 | N+1 |
| 2 (2, 6, 10, ...) | 0 | 1 | N+2 |
| 3 (3, 7, 11, ...) | 0 | 0 | N+1 |
| 0 (4, 8, 12, ...) | 0 | 0 | N |


See the pulse-loss detection flow chart:

<figure>
<img src="images/pulse_loss_detection_flow_chart.png" alt="pulse loss detection flow" width="900">
<figcaption>pulse loss detection flow</figcaption>
</figure>

### 8d. Z (index) pulse support

Optional. The firmware reads the Z pin only when `Z_PULSE_ENABLE` is 1 (`firmware/include/macros.inc`), and the host only reads the Z results when `TEST_Z_PULSE` is defined (`mcuplus/pru_eqep_example.c`). The two switches are independent and nothing warns if only one is set (same pattern as section 8c):

- **Firmware Z on, `TEST_Z_PULSE` not defined:** the host loads TX_PRU1 (Ch5) with GPI13 as its A input, while PRU1 (Ch4) uses the same GPI13 as its Z input. Channel 5 therefore counts channel 4's Z edges as A edges. The host does not read the Z results in this build, so nothing reports this. Do not run this combination.
- **Firmware Z off, `TEST_Z_PULSE` defined:** the host polls `Z_CNT`/`Z_LATCH`/PCEF, but the firmware never samples Z and never increments `Z_CNT`, so no marker is ever counted. Channel 5 is not loaded in this build either (`NUM_CHANNELS` is 5).

**Mutually exclusive with pulse-loss detection:** `Z_PULSE_ENABLE` and `PULSE_LOSS_DETECTION` cannot both be 1 — both act on reverse (decrement) edges, so enabling both would misreport them. Enforced at build time (`.emsg` in `firmware/include/macros.inc`, `#error` in `mcuplus/pru_eqep_example.c`). The firmware and host guards are separate, so the cross-check between the two switches is not automatic (same caveat as section 8c).

**Default values:** both sides default to Z **off** and agree: `firmware/include/macros.inc` has `Z_PULSE_ENABLE .set 0` (so Z is masked out of the change detect and Z edges never wake the loop) and `mcuplus/pru_eqep_example.c` has `TEST_Z_PULSE` commented out (so `NUM_CHANNELS` is 6 and all six channels run). `Z_ACTIVE_LOW .set 1` is only consulted when Z is on. `PULSE_LOSS_DETECTION .set 0` and `TEST_PULSE_LOSS` commented out are the pulse-loss defaults (section 8c). **The two switches must be changed together** — if they disagree, the Z build silently misbehaves as described in the bullets above (host polls counters the firmware never updates, and Ch5 is dropped).

**Channel count with Z enabled:** the number of active channels depends on the host define, not on the firmware switch. When `TEST_Z_PULSE` is defined, `NUM_CHANNELS` in `mcuplus/pru_eqep_example.c` is 5 instead of 6, the host skips loading/starting the TX_PRU1 (Ch5) firmware (`EQEP_pruss_load_run_fw`) and skips its init, and the freed **GPI13** becomes channel 4's (PRU1) Z pin — see the `Z_SIGNAL_GPI`/`A_B_Z_GPI_mask` in the PRU1 block of `firmware/include/memory.inc` and the Z table in section 6 for every channel's Z header pin. When `TEST_Z_PULSE` is not defined, all six channels are used even if the firmware Z switch is on (see the warning above).

1. In `firmware/include/macros.inc`, set `Z_PULSE_ENABLE` to 1 to enable Z support, or to 0 for the non-Z build (Z masked out of the A/B decode).
2. In `firmware/include/macros.inc`, set `Z_ACTIVE_LOW` to match the encoder's Z polarity (see below). Only used when `Z_PULSE_ENABLE` is 1.
3. In `mcuplus/pru_eqep_example.c`, `#define TEST_Z_PULSE` enables the host side. It is **commented out by default** (matching `Z_PULSE_ENABLE = 0`); to enable Z, uncomment it. Set `QPOSMAX_HOST` to the same value as `QPOSMAX` in `macros.inc` (3999 for a 1000 PPR encoder).
4. Rebuild and reflash the firmware and the R5F project. Both are compile-time switches. Set both sides to the same state (both on or both off).

**Choosing `Z_ACTIVE_LOW`:**

| `Z_ACTIVE_LOW` | Z idle level | Index marker window |
|---|---|---|
| 0 | Low | Z high |
| 1 | High | Z low |

Take the Z idle level and pulse polarity from the encoder datasheet. If the datasheet is unclear, scope Z while turning the encoder slowly by hand: the level Z sits at away from the index is the idle level, and the short excursion at the index is the marker window.

**Behaviour when `Z_PULSE_ENABLE` = 1 (locked index marker, modelled on the eQEP first-index-marker behaviour):**

- Z-only edges (Z changes while A and B do not) exit before the ring-buffer write. They add no timestamp ring entry and do not affect the host speed calculation. Their elapsed time is still accumulated into `time_stamp`, so the next real A/B edge picks up the full interval — but each wakeup loses ~9 cycles between the CYCLCNT read and the clear (simulator, LP-AM243 CTRL timing), so an interval bounded by a Z-only wakeup is ~18 cycles short. They never touch `QPOS`, `LAST_DIR` or the phase error count.
- The first A/B edge seen inside the Z window after boot is the first index marker. It only locks that physical A/B transition (and its mirror for the opposite direction). No PCEF check is made on this first marker.
- On every later revolution, an A/B edge inside the Z window is a marker only if it is the locked transition (or the mirror when direction is reversed).
- A phase-error edge never acts as a marker.
- At a marker, the PRU increments the PRU-owned `PCEF` counter (u32) if the `QPOS` value about to be latched was not `QPOSMAX` before a forward marker, or not 0 before a reverse marker. It then stores the latched `QPOS` into `Z_LATCH` (u32), increments the PRU-owned marker counter `Z_CNT` (u32) in DMEM1, resets `QPOS` to 0 (forward) or `QPOSMAX` (reverse), and writes `CH_POS` and `LAST_DIR`.
- The host never writes `Z_CNT` and never clears anything for markers. It reads `Z_CNT` and diffs it against its last value (the same pattern as the phase-error counter), then reads `Z_LATCH` after the counter so the latch holds the newest marker. If more than one marker passed between two reads, it prints a warning, and the latch then holds the newest marker only.
- `PCEF` is a PRU-owned u32 counter (single-owner rule, same as `PHASE_ERR_CNT` and the pulse-loss counter): the PRU increments it, the host only reads and diffs it — the host never writes it, so no PCEF event can be lost to a host clear. `EQEP_PRU_clearPcefFlag` clears only the R5F-local `pcef_flag` and re-arms the one-shot print; it never touches DMEM.

**Interpreting the result (healthy encoder, after the first marker):**

| Marker direction | Latched `QPOS` expected | `PCEF` counter delta expected |
|---|---|---|
| Forward | `QPOSMAX` (3999) | 0 |
| Reverse | 0 | 0 |

A different latched value increments `PCEF`, meaning counts were lost or added on that channel. For example, a disconnected A line. The assumption is `QPOSMAX` = 4 × lines per revolution − 1. If the encoder differs, change `QPOSMAX` in `macros.inc` and `QPOSMAX_HOST` together.

**Host side (`mcuplus/`):**

| Item | Where | Purpose |
|---|---|---|
| `TEST_Z_PULSE` / `QPOSMAX_HOST` | `pru_eqep_example.c` | Enable Z polling; expected latch value for the prints |
| `z_latch_base`, `z_cnt_base`, `pcef_base` | `eqep_diagnostic.h` (`ABZ_Config`) | DMEM1 pointers for `Z_LATCH`, `Z_CNT` and `PCEF` |
| `z_latch`, `z_event_count`, `z_cnt_last_seen`, `pcef_count`, `pcef_count_last_seen`, `pcef_flag` | `eqep_diagnostic.h` (`ABZ_Config`) | Last latched `QPOS`, last read marker count, last-read PCEF counter, last-seen PCEF counter, and the host-local PCEF sticky flag |
| `void EQEP_PRU_clearPcefFlag(uint8_t channel)` | `pru_eqep_example.c` | Clears only the R5F-local `pcef_flag` and re-arms the one-shot PCEF print; never writes DMEM (PCEF is a PRU-owned counter, single-owner rule). The example does not call it by itself. |

Console output with `TEST_Z_PULSE`:

- One event line per marker: `[Z] ChN marker #K: latched QPOS=..., QPOS after reset=..., dir=..., PCEF=...`
- A warning line when more than one marker passed between two host reads: `[Z] ChN WARNING: N marker(s) overwritten before the host read them (latch shows the most recent)`
- A one-shot line when PCEF first becomes set: `[Z] ChN PCEF SET: ...`
- Three extra lines in the once-per-second summary (Z markers, Z latched QPOS, PCEF). These print only when `TEST_PULSE_LOSS` is not defined.
- In the once-per-second summary, **Ch5 is printed as `n/a`** when `TEST_Z_PULSE` is defined (see the channel-count note in section 6).

**Validation status:**

- **Hardware (user bench):** channels 0-4 with Z pulse (Z pin per channel as in the section 6 Z table), 1000-line encoder, Z idle-high/active-low. Reverse-first lock, then forward markers, with correct latches (0 / 3999) and `PCEF` counter unchanged over several revolutions in both directions. `PCEF` incremented after A was deliberately disconnected while turning. Ch5 has no Z pin (TX_PRU1 not loaded in the Z build).
- **Simulator (PRU0 core, Z active-high, `Z_PULSE_ENABLE` = 1):** locked-marker functional cases passed (marker, mirror, PCEF, phase-error and skew cases, both polarities, first-marker combinations).
- **Build:** all six cores assemble cleanly with Z off, with Z on active-low and with Z on active-high. The pulse-loss guard (`.emsg`) aborts the build as intended when both switches are set (clpru, simulator work).
- **Timestamp behaviour of Z-only wakeups:** Z-only wakeups do keep accumulating `time_stamp`; every wakeup (Z-only or A/B) loses ~9 cycles between the CYCLCNT read and the clear, so an interval containing a Z pulse is ~18 cycles short (simulator, LP-AM243 CTRL timing). Not verified on hardware.
- **Simulator cycle cost (Z on), poll-to-poll** over all four A/B transitions in both directions, with and without ring wrap (6-cycle CTRL read per LP-AM243):

  | Path, poll to poll | Forward | Reverse |
  |---|---|---|
  | Normal edge | 51-53 | 53-55 |
  | First marker | 71-73 | 70-72 |
  | Later marker, count correct | 63-65 | 63-65 |
  | Later marker, PCEF incremented | 70-72 | 69-71 |

  All paths add +2 cycles on a ring-buffer wrap. Z off: 48/49 fwd/rev; Z-only wakeup 29. **Worst case 75 cycles** (first marker, edge ending with A and B both high, on the ring-wrap edge) — the whole 75-cycle budget at 4 MHz / 300 MHz; a PCEF marker reaches 74. **No margin left at 4 MHz with Z enabled.**

**Not verified:**

- Back-to-back edges were not measured (the cycle costs above are poll-to-poll, not edge-to-edge).
- Edge rates with Z enabled.
- Z held inside the marker window for several quadrature cycles. A Z level held in the window makes every recurrence of the locked transition a marker, so it gives one marker per 4 edges, not one per revolution.
- Forward-first lock and `Z_ACTIVE_LOW` = 0 on hardware.
- The new `Z_CNT` counter on hardware.
- High speeds, other channels, and `EQEP_PRU_clearPcefFlag` on hardware.

**Known limitations:**

- (a) If the host does not read `Z_CNT` before two markers occur, the latch of the earlier marker is lost. The count still shows that it happened, and the host prints a warning.
- (b) The marker is evaluated on the Z level at the moment of the A/B edge. If Z is skewed enough relative to the A/B edge to miss the locked transition, that revolution's marker can be missed. This is a hardware/design limitation and has not been characterised. See also (g) for the gated-Z case of this.
- (c) PCEF is not evaluated on the first marker after boot.
- (d) The first marker after reset locks whichever transition occurs first inside the Z window, so the physical zero position depends on the direction and transition at that moment. This matches eQEP first-index-marker behaviour.
- (e) With Z enabled, normal edges cost ~+4 cycles vs Z off (51-53/53-55 vs 48/49, simulator); worst case 75 cycles (first marker ending with A/B = 11 on a ring-wrap edge) — no margin left at 4 MHz / 300 MHz (cycle-cost table in "Validation status").
- (f) Z held inside the marker window for several quadrature cycles produces one marker per 4 edges (see "Not verified").
- (g) **Gated index pulses are only partially supported.** The marker decision samples the Z level at the instant of the A/B edge, so the locked transition is only detected when Z is high at that exact edge. With a *gated* Z (high only while the shaft is inside one A/B state — rises with the edge into the index state, falls with the edge out of it), the firmware locks the entry edge; on the reverse crossing of that same physical edge Z is already low, so the marker is missed. In simulation, forward markers were counted but reverse markers were not: `Z_CNT`/`Z_LATCH` unchanged while `QPOS` still wrapped correctly. **This locked-marker method is therefore only fully applicable to ungated Z pulses** (Z high across a wide window around the index, so both directions cross the locked edge while Z is high). With a gated Z, reverse revolutions go unchecked (no marker, no PCEF).

### 8e. Phase error detection

When a phase error is detected, the phase error flag is set for the corresponding channel based on detecting invalid transitions of the A/B signals. The PRU firmware's LUT lookup returns `3` for these transitions, increments `PHASE_ERR_CNT` in DMEM1, and skips the QPOS update for that edge. The R5F polls `PHASE_ERR_CNT` every pass and sets `phase_error_flag` when it changes. Use `EQEP_PRU_clearPhaseErrorFlag(channel)` in `mcuplus/pru_eqep_example.c` to clear the flag, and check `create_lut()` to see which transitions are marked as phase error.

## 9. Steps to run the example

1. Open CCS and import the PRU EQEP example (`open-pru\examples\pru_eqep`) from the Open-pru repo. Import the projects for `r5fss0-0`, `icss_g0_pru0`, `icss_g0_pru1`, `icss_g0_rtu_pru0`, `icss_g0_rtu_pru1`, `icss_g0_tx_pru0`, and `icss_g0_tx_pru1`. All six PRU cores are built. With the default non-Z build (`TEST_Z_PULSE` not defined) all six are used; with `TEST_Z_PULSE` defined, TX_PRU1 is built but not loaded or started, and only five channels run (section 8d).
2. Build the `pru0`, `pru1`, `tx_pru0`, `tx_pru1`, `rtu_pru0`, and `rtu_pru1` projects first. This generates the header files containing the binary for all six cores.
3. Build the `pru_eqep_am243x-lp_r5fss0-0_freertos_ti-arm-clang` project (hereafter the "r5f project").
4. Connect the encoder to the PRU GPI pins for each channel as configured in `firmware/include/memory.inc`. See section 6 for the A/B (and Z, if enabled) pin tables.
5. Power on the AM243x LaunchPad. If this is your first time with the launchpad, go through the "Getting started" section of the MCU+ SDK.
6. In CCS, open the Target Configuration window (View → Target Configuration), then launch a target configuration by right-clicking the `AM2434_ALX.ccxml` file and selecting "Launch Selected Configuration".
7. In the Debug window, select the r5f project, load the corresponding `.out` file, and press "Resume" to start the example.
8. To see the status prints (Speeds/Positions/Directions/PhaseErr), open a serial terminal on the AM243x-LP's onboard USB-UART port (the `CONFIG_UART_CONSOLE` instance, USART0) at **921600 baud**. The baud rate is set in `mcuplus/am243x-lp/r5fss0-0_freertos/example.syscfg`.

## 10. References

- [PRU-ICSS Documentation](https://www.ti.com/tool/PRU-ICSS)
- [MCU+ SDK AM243x](https://www.ti.com/tool/MCU-PLUS-SDK-AM243X)
- [AM243x-LP LaunchPad tool page](https://www.ti.com/tool/LP-AM243)
- [PRU-CGT (ti-pru-cgt) tool page](https://www.ti.com/tool/PRU-CGT) — required toolchain, see Steps to Run
- SPRU790D — [AM243x/AM64x eQEP peripheral reference](https://www.ti.com/lit/ug/spruim2h/spruim2h.pdf) (real hardware eQEP semantics this PRU implementation approximates: diagonal-transition/phase-error definition, QPOSMAX/PCRM behavior)
- [PRU-ICSS Reference Guide](https://www.ti.com/lit/ug/spruij1/spruij1.pdf) — PRU core architecture, DMEM/load-share mode, INTC

## 11. Supported Combinations

Refer to open-pru/examples/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

## 12. Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware | Software                                |
| --------- | -------- | --------------------------------------- |
| am243x    | LP-AM243 | MCU PLUS SDK 11.1.0.19, OpenPRU 2026.02.00 |

# PRU EQEP Project

## Introduction

This example provides a PRU-based implementation of an eQEP (quadrature encoder) peripheral using the six PRU cores of ICSSG0 to enable six channels. The firmware emulates hardware eQEP functionality for incremental encoders, providing position counting, direction detection, speed calculation, and phase-error detection for up to six independent channels. The design is intended as a software alternative to the hardware eQEP peripheral, with R5F application code for polling.

## Overview

The PRU EQEP project targets AM243x-LP devices and uses RTU_PRU, PRU, and TX_PRU cores to process A/B quadrature signals. Each channel implements edge detection with timestamp capture, LUT-based quadrature decoding, and a wrap-around position counter with configurable QPOSMAX. Firmware publishes position, speed, direction, and phase-error counters to PRU DMEM, which the R5F application reads. Key capabilities include multi-channel simultaneous operation, phase-error and pulse-loss detection, and support for both simulated ePWM sources and real physical encoders.

## 1. Testing Done

The PRU eQEP implementation has been bench-validated against a real hardware eQEP peripheral (AM263x-LP, `eqep_position_speed` example) and a physical incremental encoder. Summary of what has been run:

| Area | Coverage |
|---|---|
| Multi-channel operation | 3-channel and full 6-channel simultaneous operation, confirming correct GPI byte wiring (`r31.b0/b1/b2`) across all core types (RTU_PRU, PRU, TX_PRU) |
| Position accuracy | A real physical encoder wired to both the PRU firmware and the AM263x-LP's hardware eQEP0 at the same time shows matching position counts on both — PRU `QPOS` and hardware `QPOSCNT` agree for the same edge stream |
| Direction correctness | Verified with a real physical encoder (forward/reverse) and with a deterministic forward-N/reverse-N pulse sequence — `QPOS` returns exactly to its starting value |
| Mixed concurrent sources | 3 channels driven from an ePWM-based signal source, 3 from a real encoder, running at once — confirms cross-channel independence |
| Phase-error detection | Negative test: A and B tied to the same physical signal, forcing every transition through the diagonal/invalid states — counter increments, flag sets, and clears correctly with no false positives on a subsequent normal run |
| Speed calculation | Swept across 1 kHz – 500 kHz — see "Parameter Ranges Tested" below |
| `QPOS` wraparound | Bench Tested with `QPOSMAX` = 3999: `QPOS` wraps correctly from 3999 to 0 in the forward direction and from 0 to 3999 in the reverse direction |
| Pulse-loss detection | **Not bench-tested** — a real pulse-loss condition was hard to produce on hardware. Verified in the PRU simulator only (see section 8c) |
| Z (index) marker and PCEF | Bench-tested on Ch0 only (1000-line encoder, Z idle-high/active-low), reverse-first lock then forward markers, both directions; PCEF set on deliberate A disconnect. Simulator-tested on PRU0. See section 8d "Validation status" |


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
| Saleae logic analyzer | Independent edge-count ground truth, used to validate PRU/hardware-eQEP position counts | Probe leads clipped directly onto the same A/B header pins as the channel under test (section 6) — no dedicated header, just an extra tap on the existing wire |
| Host PC | Debug console / CCS debug session | USB to AM243x-LP UART0 (via onboard USB-UART) and JTAG/XDS for CCS |

**Multiple simultaneous sources:** in the mixed-source test (3 ePWM + 3 real encoder), both sources were connected at the same time to different channel groups — Ch0-2 fanned out from the AM263x-LP ePWM pair (3a), Ch3-5 from the physical encoder (3b) — with no shared/multiplexed wiring *between* the two source types.

**If you need to wire a different channel or source than what's listed above:** find the target channel's A/B header pins in section 6's table, then run a wire from your source's A/B output pins directly to those — there's no additional configuration needed on the AM243x-LP side beyond the physical connection, since `example.syscfg`/`memory.inc` already define which GPI (and therefore which header pin) each channel listens on. If you're changing which physical pin a channel uses (not just which source drives it), see "Changing A/B/Z Pin Assignments" in the Configuration Guide instead.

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

Note: the firmware does not raise any interrupt. It only publishes the timestamp ring buffer, write pointer, `QPOS`, last direction and phase-error counter to DMEM, and the R5F application polls them (see 5b). When `Z_PULSE_ENABLE` is 1, it also publishes the Z latch, Z flag and PCEF byte at each index marker (section 8d).

### 5b. R5F Application Flow (`mcuplus/pru_eqep_example.c`, polling mode)

<figure>
<img src="images/r5f_application_flow.jpg" alt="pru_eqep R5F application flow" width="900">
<figcaption>R5F application flow — init, LUT write, startup sync, polling loop (pru_eqep_example.c)</figcaption>
</figure>

Note: phase-error and position/direction reads happen every pass, unconditionally — only the speed calculation is gated by `EQEP_EDGE_THRESHOLD`. There are no ISRs anywhere in this flow (see "Switching from Polling Mode to Interrupt Mode" below for the alternative).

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

Z (index) pins are optional and only used when `Z_PULSE_ENABLE` is 1 (section 8d). The Z GPI for each core is `Z_SIGNAL_GPI` in `firmware/include/memory.inc`; the matching header pins are not listed in this table yet and should be taken from `example.syscfg`. 

## 7. Debug Tips

- **Check `PhaseErr` first if position looks wrong.** Phase error is detected when A and B transition simultaneously — the PRU firmware's LUT lookup returns `3` (diagonal/invalid state), increments `PHASE_ERR_CNT` in DMEM1 for that channel, and skips the QPOS update for that edge. On the R5F side, the polling loop compares `PHASE_ERR_CNT` against `phase_err_count_last_seen` each pass — if it has moved, `phase_error_flag` is set to `1` (sticky). The 1-second status print logs this as `PhaseErr: Ch0=... Ch5=...`. The phase-error edge itself is skipped rather than miscounted, but the edges that caused it are still missing from `QPOS` (e.g. losing 1 pulse leaves `QPOS` 2 counts short, see section 8c), so a set flag means real edges are being lost or misread — check wiring/noise on that channel's A/B lines. To clear the flag once the root cause is fixed, call `EQEP_PRU_clearPhaseErrorFlag(channel)` — this zeroes only the R5F-local `phase_error_flag` and never touches DMEM1 or the PRU-side `PHASE_ERR_CNT` (single-owner rule: PRU owns that counter, R5F only reads it).
- **`QPOS` lags the ring buffer by one edge.** The firmware publishes the timestamp/write-pointer for the *current* edge before updating `QPOS` for it — this is expected, not a bug, if you see `QPOS` one edge "behind" the buffer contents in a memory dump.
- **Speed reads 0 or garbage after ~55ms of silence on a channel.** `EQEP_Get_Speed_ABZ`'s `delta_t` is derived from a 24-bit-masked timestamp that wraps every ~55ms at 300 MHz — a divide-by-zero guard is not yet in place. If you hit this, it's the known gap, not new.
- **Direction flips unexpectedly.** Direction is read directly from firmware's `LAST_DIR_OFFSET` (`1`=increment, `2`=decrement), published by the PRU on every processed edge — not inferred from a `QPOSCOUNT` diff on the R5F side. An earlier diff-based approach (re-wrapping `QPOSCOUNT - prev_QPOS` into `[-modulus/2, modulus/2)`) was replaced because it can report the wrong sign if R5F stalls long enough that the true displacement between polls exceeds `modulus/2` — firmware always knows the true direction of the edge it just processed, so it publishes that directly instead of R5F reconstructing it after the fact. If you see a wrong direction reading, check that `last_dir_base` is wired to the correct per-channel `LAST_DIR_OFFSET` before suspecting anything else.
- **A channel shows no activity at all.** Confirm `A_B_Z_GPI_mask`/`A_SIGNAL_GPI`/`B_SIGNAL_GPI` in `memory.inc` for that core match the actual pin wiring and `example.syscfg` mux assignment — the two must agree (see "Configuring A/B/Z Pin Assignments").
- **Check the raw A/B input directly on `r31` before suspecting firmware logic.** Each PRU core's live GPI state is `r31` — halt the core in a CCS debug session (Registers view or `r31` in the Watch window) and confirm the bits toggle as the encoder is rotated by hand:
  - RTU_PRU0/PRU0/TX_PRU0 (Ch0/1/2) all read the *same* physical byte, `r31.b0` — use each core's `A_B_Z_GPI_mask` from `memory.inc` to know which bits in that shared byte are that channel's A/B (e.g. Ch0 = bits 0,1; Ch1 = bits 2,3; Ch2 = bits 4,5).
  - RTU_PRU1 (Ch3) reads its own slice's `r31.b0`; PRU1/TX_PRU1 (Ch4/Ch5) read `r31.b1` instead — same idea, different byte.
  - If `r31` never changes while the encoder is turning, the problem is upstream of the firmware entirely (wiring, `example.syscfg` pinmux, or a dead encoder) — no point debugging `main.asm`'s edge-detection logic until this checks out.
  - If `r31` toggles correctly but `QPOS`/`write_ptr_offset` in DMEM1 don't move, the input path is fine and the bug is in the firmware's edge-detect/LUT logic instead — this check is what narrows down which side of that boundary to debug.
- **TX_PRU channels (Ch2/Ch5) behave oddly right after boot.** TX_PRU cores can't access DMEM directly — confirm `ABZ_enable_load_share_mode()` ran successfully for that slice before any channel-2/5 debugging; if load-share mode isn't enabled, TX_PRU0/1 can't reach PRU DATARAM at all.
- **Use the CCS Memory Browser on DMEM1** (`0x00`–`0x14` write pointers, `0x1C`–`0x30` QPOS, `0x34`–`0x48` phase-error counters, `0x64`–`0x78` last-direction, `0x94`–`0xA8` Z latch, `0xAC`–`0xC0` Z flag, `0xC4`–`0xD8` PCEF, `0xF0` LUT) to see raw per-channel state without instrumenting the R5F app.

## 8. Configuration Guide

How to change commonly-adjusted parameters in this firmware/application. Each subsection below is a self-contained worked example.

### 8a. Changing A/B/Z Pin Assignments

1. Update `A_SIGNAL_GPI`, `B_SIGNAL_GPI`, `Z_SIGNAL_GPI`, and `A_B_Z_GPI_mask` in `firmware/include/memory.inc`, in that core's `.if $isdefed(...)` block.
2. Update the corresponding GPI pin's mux assignment in `example.syscfg` (`PruGPIO[...].PRU_ICSSG0_PRU.GPIx`) — see the pin table in section 6 for current net-name mappings.
3. Rebuild the firmware project for that core and the R5F project. Both `memory.inc` and `example.syscfg` must agree — a mismatch here silently wires the firmware to the wrong physical pin.

Constraint: pin choice is only free *within* the byte a core type already reads (RTU_PRU → GPI0-7, PRU → GPI8-15, TX_PRU → GPI16-23) — that byte split is hardware-fixed, not configurable.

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

**Not yet runtime-configurable** — `QPOSMAX` is a per-build constant (`firmware/include/macros.inc`), shared identically across all 6 cores/channels.

### 8c. Enabling Pulse Loss test following phase/direction method 

**Both of the following switches must be set for this test.** They are independent, and nothing warns if only one is set:

1. In `mcuplus/pru_eqep_example.c`, change `/* #define TEST_PULSE_LOSS */` to `#define TEST_PULSE_LOSS` (remove the surrounding `/*` and `*/`) to enable pulse loss detection (disabled by default)
2. Set `PULSE_LOSS_DETECTION` to 1 in `firmware/include/macros.inc` to enable the firmware pulse loss detection via detecting reverse edges (disabled by default) 

If only `TEST_PULSE_LOSS` is set, the firmware never counts reverse edges, so the 2, 6, 10, ... pulse-loss cases are silently missed and `pulse_loss_flag` stays 0 (only the phase-error cases are still reported through `phase_error_flag`). If only `PULSE_LOSS_DETECTION` is set, the firmware counts reverse edges but the R5F never reads the counter. Rebuild and reflash both the firmware and the R5F project after changing either switch.

So during this test, if either `pulse_loss_flag` or `phase_error_flag` is set and if the A,B signal is valid according to what the PRU EQEP expects, then there is a pulse loss 

`Note`
1. This test assumes that the fixed direction is forward (+1). Any reverse edge is counted as a pulse loss, so encoder vibration or dither at standstill (one step back and forth, with no pulse actually lost) also increments the pulse-loss counter and sets `pulse_loss_flag`
2. Enabling the test adds 6 cycles in the worst case when a reverse edge is actually detected to the firmware cycle budget 
3. The Z input is masked out of the A/B decode when `Z_PULSE_ENABLE` is 0 (`A_B_ONLY_mask` in `firmware/include/memory.inc`), so Z edges do not add phase errors or touch `QPOS`/`LAST_DIR`. Earlier firmware counted Z toggling while A/B is `01` or `10` as two phase errors, so `phase_error_flag` could be set without any lost pulse; this no longer happens, and the change only affects hardware with Z wired. With `Z_PULSE_ENABLE` set to 1, Z-only edges are timestamped but still do not change `QPOS` or the phase error count (section 8d).

Assumming that the direction of the A,B pulses is fixed to forward,
Quadrature A/B signals can only change in one of two fixed sequences:

Forward: 00 → 10 → 11 → 01 → 00 → ...
Reverse: 00 → 01 → 11 → 10 → 00 → ...
If the encoder is running forward and an edge gets missed, the state machine skips a step. Skipping a step lands on a state that is either:

Diagonal (e.g. 00 → 11) — invalid for either direction — flagged as a phase error.
A valid reverse step — looks exactly like the encoder went backward — shows up as direction = decrement.
The same state it started from — no transition at all, invisible.
So: if you know the encoder should only move forward, any phase error or any decrement direction means a pulse was lost.

Use `EQEP_PRU_clearPulseLossFlag(channel)` function defined in `mcuplus/pru_eqep_example.c` to clear the pulse loss flag for the corresponding channel 

#### What it catches, and what it doesn't : 

|Count of Pulses lost| what the loss looks like | Direction and error determination
|---|---|---| 
|1, 5, 9, ...	| Diagonal transition |	Phase error
|2, 6, 10, ...	|Looks like a reverse step	| Direction = decrement
|3, 7, 11, ...	|same state	| Not detected 
|4, 8, 12, ...	|normal forward behavior	| Not detected

Losing pulses in count of 3, 7, 11, ... brings the A, B signals to the same state machine and losing pulses in count of 4,8,12 looks like a normal forward step — there's nothing left to notice. This is a limitation of quadrature encoding itself, not something the firmware can fix. A Z (index) pulse can close part of this gap: with `Z_PULSE_ENABLE` set to 1 (section 8d), the `QPOS` latched at each index marker is checked against its expected value and PCEF is set on a mismatch. See section 8d for what this does and does not cover.

Pulse loss leaves QPOS short. For N lost pulses in forward motion:

|N mod 4	| Phase errors | Reverse edges counted | QPOS short by
|---|---|---|---|
|1 (1, 5, 9, ...)	| 1 | 0 | N+1
|2 (2, 6, 10, ...)	| 0 | 1 | N+2
|3 (3, 7, 11, ...)	| 0 | 0 | N+1
|0 (4, 8, 12, ...)	| 0 | 0 | N


Check out the below flow chart for more details :

<figure>
<img src="images/pulse_loss_detection_flow_chart.png" alt="pulse loss detection flow" width="900">
<figcaption>pulse loss detection flow</figcaption>
</figure>

### 8d. Z (index) pulse support

Optional. The firmware reads the Z pin only when `Z_PULSE_ENABLE` is 1, and the host only polls the Z results when `TEST_Z_PULSE` is defined. Both switches must be set together; nothing warns if only one is set, in the same way as section 8c.

**Default values:** Z support is off by default. `firmware/include/macros.inc` has `Z_PULSE_ENABLE .set 0` (and `Z_ACTIVE_LOW .set 1`, which only takes effect when Z support is enabled), and `mcuplus/pru_eqep_example.c` has `TEST_Z_PULSE` commented out (line 97). Enable both together to use Z.

1. In `firmware/include/macros.inc`, set `Z_PULSE_ENABLE` to 1 to enable Z support, or to 0 for the non-Z build (Z masked out of the A/B decode).
2. In `firmware/include/macros.inc`, set `Z_ACTIVE_LOW` to match the encoder's Z polarity (see below). Only used when `Z_PULSE_ENABLE` is 1.
3. In `mcuplus/pru_eqep_example.c`, `#define TEST_Z_PULSE` enables the host side (remove the leading `/*` comment to enable, or comment it out to disable). Set `QPOSMAX_HOST` to the same value as `QPOSMAX` in `macros.inc` (3999 for a 1000 PPR encoder).
4. Rebuild and reflash the firmware and the R5F project. Both are compile-time switches.

**Choosing `Z_ACTIVE_LOW`:**

| `Z_ACTIVE_LOW` | Z idle level | Index marker window |
|---|---|---|
| 0 | Low | Z high |
| 1 | High | Z low |

Take the Z idle level and pulse polarity from the encoder datasheet. If the datasheet is unclear, scope Z while turning the encoder slowly by hand: the level Z sits at away from the index is the idle level, and the short excursion at the index is the marker window.

**Behaviour when `Z_PULSE_ENABLE` = 1 (locked index marker, modelled on the eQEP first-index-marker behaviour):**

- Z-only edges are timestamped but never touch `QPOS`, `LAST_DIR` or the phase error count.
- The first A/B edge seen inside the Z window after boot is the first index marker. It only locks that physical A/B transition (and its mirror for the opposite direction). No PCEF check is made on this first marker.
- On every later revolution, an A/B edge inside the Z window is a marker only if it is the locked transition (or the mirror when direction is reversed).
- A phase-error edge never acts as a marker.
- At a marker, the PRU latches `QPOS` into `Z_LATCH` and sets `Z_FLAG` to 1. It sets `PCEF` to 1 (sticky) if the latched `QPOS` was not `QPOSMAX` before a forward marker, or not 0 before a reverse marker. It then resets `QPOS` to 0 (forward) or `QPOSMAX` (reverse), and writes `CH_POS` and `LAST_DIR`.
- `Z_FLAG` is cleared by the host after it reads `Z_LATCH`. `PCEF` is cleared by the host with `EQEP_PRU_clearPcefFlag`.

**Interpreting the result (healthy encoder, after the first marker):**

| Marker direction | Latched `QPOS` expected | `PCEF` expected |
|---|---|---|
| Forward | `QPOSMAX` (3999) | 0 |
| Reverse | 0 | 0 |

A different latched value with `PCEF` = 1 means counts were lost or added on that channel. For example, a disconnected A line. The assumption is `QPOSMAX` = 4 × lines per revolution − 1. If the encoder differs, change `QPOSMAX` in `macros.inc` and `QPOSMAX_HOST` together.

**Host side (`mcuplus/`):**

| Item | Where | Purpose |
|---|---|---|
| `TEST_Z_PULSE` / `QPOSMAX_HOST` | `pru_eqep_example.c` | Enable Z polling; expected latch value for the prints |
| `z_latch_base`, `z_flag_base`, `pcef_base` | `eqep_diagnostic.h` (`ABZ_Config`) | DMEM1 pointers for `Z_LATCH`, `Z_FLAG` and `PCEF` |
| `z_latch`, `z_event_count`, `pcef_flag` | `eqep_diagnostic.h` (`ABZ_Config`) | Last latched `QPOS`, marker count, and last-read PCEF |
| `void EQEP_PRU_clearPcefFlag(uint8_t channel)` | `pru_eqep_example.c` | Writes 0 to the PCEF byte in DMEM1 (PCEF is a sticky PRU-set byte that the host re-reads every pass, so a host-local clear would be undone), clears `pcef_flag` and re-arms the one-shot PCEF print. The example does not call it by itself. |

Console output with `TEST_Z_PULSE`:

- One event line per marker: `[Z] ChN marker #K: latched QPOS=..., QPOS after reset=..., dir=..., PCEF=...`
- A one-shot line when PCEF first becomes set: `[Z] ChN PCEF SET: ...`
- Three extra lines in the once-per-second summary (Z markers, Z latched QPOS, PCEF). These print only when `TEST_PULSE_LOSS` is not defined.

**Validation status:**

- **Hardware (user bench):** channel 0 only, 1000-line encoder, Z idle-high/active-low. Reverse-first lock, then forward markers, with correct latches (0 / 3999) and `PCEF` = 0 over several revolutions in both directions. `PCEF` set after A was deliberately disconnected while turning.
- **Not yet hardware-tested:** forward-first lock, high speeds, other channels, `Z_ACTIVE_LOW` = 0 polarity, `EQEP_PRU_clearPcefFlag`.
- **Simulator (PRU0 core, Z active-high, `Z_PULSE_ENABLE` = 1):** locked-marker functional cases passed. Cycle measurement (simulator model, not silicon): worst-case detect + handle is about 65 cycles against the 75-cycle budget at 4 MHz / 300 MHz for isolated edges. The first marker after boot is the worst path. Back-to-back edges were not measured.
- The simulator results are not hardware proof. The polarity option and the Z-disabled mask change have not yet been simulated or assembled.

**Known limitations:**

- (a) If the host does not clear `Z_FLAG` before the next marker, `Z_LATCH` is overwritten. There is no overrun counter yet; one may be added later.
- (b) The marker is evaluated on the Z level at the moment of the A/B edge. If Z is skewed enough relative to the A/B edge to miss the locked transition, that revolution's marker can be missed. This is a hardware/design limitation and has not been characterised.
- (c) PCEF is not evaluated on the first marker after boot.
- (d) The first marker after reset locks whichever transition occurs first inside the Z window, so the physical zero position depends on the direction and transition at that moment. This matches eQEP first-index-marker behaviour.
- (e) Per-edge cycle cost with Z enabled is +4 cycles on normal edges (simulator).

### 8e. Phase error detection 

When a phase error is detected then the phase error flag will set for the corresponding channel which is based on detecting invalid transitions of the A/B signals.

Use `EQEP_PRU_clearPhaseErrorFlag(channel)` function defined in `mcuplus/pru_eqep_example.c` to clear the phase error flag for the corresponding channel 

Check create_lut() to see which transitions are marked as phase error

## 9. Steps to run the example 

1. Open CCS and import the PRU EQEP example (open-pru\examples\pru_eqep) from the Open-pru repo. Make sure to import projects corresponding to r5fss0-0, icss_g0_pru0, icss_g0_pru1, icss_g0_rtu_pru0, icss_g0_rtu_pru1, icss_g0_tx_pru0, icss_g0_tx_pru1 as all six cores are utilised in this example.

2. Build the pru0, pru1, tx_pru0, tx_pru1, rtu_pru0, rtu_pru1 projects first. This ensures that the header files with the binary for all six cores are generated

3. Now build the project pru_eqep_am243x-lp_r5fss0-0_freertos_ti-arm-clang (Here after will be called r5f project).
 
4. Connect the Encoder to the PRU GPI pins corresponding to each channel as per configuration made in `firmware/include/memory.inc`. Refer point 6 for connection details 

5. Power on the AM243x Launch Pad. It is recommended to go through the "Getting started" section of MCU + SDK if this is your first time working on the launchpad.
 
6. Set up Target configuration window from View>>Target Configuration. Then launch any project target configuration by right clicking on the AM2434_ALX.ccxml file and selecting "launch selected configuration"

7. From the debug window, select the r5f project and load the corresponding .out file and then press the "Resume" button to start the example in debug mode.  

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

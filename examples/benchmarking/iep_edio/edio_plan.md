# IEP EDIO benchmark: implementation plan

Executor: an agent working in `/home/a0226750local/git/open-pru_worktree/1`.
Project: `examples/benchmarking/iep_edio`.

Labels: `[OBSERVED]` = read from a file, tool output, or user statement (source given).
`[ASSUMPTION]` = inference. `[UNCERTAIN]` = unclear or conflicting source.
Keep these labels when you copy facts into code comments or the readme.

TRM = `/home/a0226750local/Documents/docs/am64x_trm_j.txt` (SPRUIM2J, April 2026).
Line numbers refer to that file.

Do not use `examples/benchmarking/iep_edio/edio.md` or the repo-root
`main.asm` as sources. This file replaces them.

---

## 1. Goal and definition of done

Measure, on AM243x PRU_ICSSG0 PRU0 or PRU1. The firmware is the same for both
cores (section 4.1):

1. **Output latency.** Compare GPO (R30) with IEP0 EDIO output (`DATA_OUT`).
2. **Input latency.** Compare GPI (R31) with IEP0 EDIO input (`DATA_IN_RAW`).
3. **EDIO swap turnaround.** Measure the time to swap an EDIO pin pair between
   output and input.
4. **Register access cost.** Measure the PRU cycle cost of `sbco` to `DATA_OUT`
   and `lbco` from `DATA_IN_RAW`.

The user will show the code to a customer today. It will not be run on
hardware first. Every open hardware question must therefore appear as a
`FIXME` action item in the code (section 7).

**Definition of done:**
- [ ] RTU_PRU0/1 and TX_PRU0/1 are removed from the project (section 4.0).
- [ ] `firmware/main.asm` implements sections 4–6.
- [ ] Every action item in section 7 is a `FIXME` comment at the relevant line
  of code. All of them are also listed in the file header.
- [ ] `python3 .claude/skills/pru-assembly/scripts/lint_pru.py --openpru examples/benchmarking/iep_edio/firmware/main.asm`
  reports no errors. Each warning is either fixed or has a one-line reason it is fine.
- [ ] `make -s pru` in `examples/benchmarking/iep_edio` passes (default
  `DEVICE ?= am243x`, `imports.mak:4`). Also try `make -s pru DEVICE=am64x` and
  report the result.
- [ ] The MCU+ build passes: `make -s` in the project directory, with
  `BUILD_MCUPLUS?=y` (`imports.mak:18`). Report the output whether it passes or fails.
- [ ] `readme.md` describes the test, the wiring, the result layout and the
  action items.
- [ ] A cycle hand-count for each timed window is written in the code comments.
- [ ] Simulator run done or skipped with a reason (section 8).
- [ ] Nothing committed unless the user asks.

**Out of scope:**
- Devices other than am243x/am64x.
- Devices with only 2 EDIO pins.
- `GPM_BIDI` (GPO/GPI bidirectional pins).
- Task manager, INTC, and the 25 ms delay from the input snippet.

---

## 2. Verified facts

### 2.1 EDIO pins and registers
- Only IEP0 EDIO reaches device pins, as `PRG<k>_IEP0_EDIO_DATA_IN_OUT[31:28]`.
  No IEP1 EDIO is pinned out. `[OBSERVED, TRM 87182–87183]`
- The DIGIO registers are at IEP0 base + offset. `[OBSERVED, TRM 1091693–1091762, 1103211–1104222]`

  | Offset | Register | Notes |
  |---|---|---|
  | 0x300 | DIGIO_CTRL | OUT_MODE [7:6] (reset 0 = RX_EOF), IN_MODE [5:4], WD_MODE [3], BIDI_MODE [2] (R, reads 1), OUTVALID_MODE [1] (reset 0) |
  | 0x30C | DIGIO_DATA_IN_RAW | "direct sample" of the EDIO pins |
  | 0x310 | DIGIO_DATA_OUT | R/W |
  | 0x314 | DIGIO_DATA_OUT_EN | 0 = driver enabled, 1 = HiZ. Reset 0. `[OBSERVED, TRM 1103929–1103931]` |
  | 0x318 | DIGIO_EXP | SW_OUTVALID [2], OUTVALID_OVR_EN [1], SW_DATA_OUT_UP [0], OUTVALID_DLY [7:4] (reset 2) |

- The TRM output procedure has three steps. `[OBSERVED, TRM 108414–108418]`
  1. Set `EXP[1] OUTVALID_OVR_EN` and `EXP[0] SW_DATA_OUT_UP`.
  2. Write `DATA_OUT`.
  3. Clear `DATA_OUT_EN` bits to drive the pins.
- Input procedure: read `DATA_IN_RAW`. `[OBSERVED, TRM 108408]`
- `SW_DATA_OUT_UP`: "Write 1h = Causes an update of pr<k>_edio_data_out by
  software data out. Read 1h = Start bit event occurred". `[OBSERVED, TRM ~1104210–1104222]`
- Figure 6-109 (DIGIO data out), as read from the image the user supplied
  (`~/Downloads/iep_digio_data_out.png`):
  - A flip-flop latches `DATA_OUT`. Its EN input is `OR(output event mux, SW_DATA_OUT_UPDATE)`.
  - Q is gated by `OR(SW_DATA_OUT_UPDATE, NAND(OUTVALID_MODE, pr1_edio_oe_ext, WD timing))`.
  - The pad buffer OE is `DATA_OUT_EN`.
  - `OUTVALID_OVR_EN` feeds only the OUTVALID delay path.

  `[OBSERVED, image]` `[ASSUMPTION]` Following the figure:
  - If `SW_DATA_OUT_UP` is a level bit that stays 1, every `DATA_OUT` write
    passes to the pad, so one write of `EXP` at init is enough.
  - If it is a self-clearing strobe, each `DATA_OUT` write needs an `EXP`
    write after it.

  The TRM does not say which. Action item AI-1.
- Figure 6-108 (DIGIO data in): `DATA_IN_RAW` connects straight from the pad.
  No flop or synchronizer is drawn on that path. `[OBSERVED, ~/Downloads/iep_digio_data_in.png]`
- The bit-to-pin mapping is inconsistent in the TRM. `[UNCERTAIN]` Action item AI-2.
  - Bits [31:28] are given in the functional text and in Figures 6-19, 6-108 and 6-109.
  - The register field text says "Only PR<k>_EDIO_DATA[0:3] are exported"
    (TRM 1103744, 1103929).
  - Design for bits [31:28].
- `BIDI_MODE` reads 1 (bidirectional), but its description says "DUE TO
  INTEGRATION, ACTUAL MODE IS UNIDIRECTIONAL IN THIS DEVICE". Unidirectional
  is defined as "direction of pins configured individually". `[OBSERVED, TRM 1103430–1103442]`
  `[ASSUMPTION]` Setting each pin's direction through `DATA_OUT_EN` works, so
  two pins can be outputs and two inputs at the same time. Action item AI-3.
- The TRM has no text on EDIO pad latency, synchronizer stages, or delay when
  switching output to input. `[OBSERVED, grep across TRM]`

### 2.2 Addressing
- `ICSS_IEP_CONST` = c26 = `0x0002_En00`, where n = `C26_BLK_INDEX` in
  `ICSSG_PRU_CTBIR1` (PRU CTRL offset 0x24) bits [7:0], reset 0.
  `[OBSERVED, TRM 91635, 1018672–1018683; icss_constant_defines.inc:105,145; icss_cntl_regs.inc:47]`
- **Decision: leave `C26_BLK_INDEX` at 0.** Address the DIGIO registers as
  `ICSS_IEP_CONST` plus a register offset, with the offset loaded into a register:

  ```
  ldi r, 0x300 + ICSS_IEP_DIGIO_<X>_REG
  ```

  - The offset is greater than 255, so it cannot be an immediate.
  - The repo symbols `ICSS_IEP_DIGIO_*_REG` are 0x00–0x18, relative to block
    index 3 (`source/firmware/common/icss_iep_regs.inc:95–102`).
  - Define `IEP_DIGIO_BLK_OFFSET .set 0x300` in `main.asm`. Do not edit the
    shared include.
  - Load all offset registers at init, outside every timed window.
  - The user accepted this approach: the extra LDI does not matter here.
- PRU CTRL registers: `ICSS_PRU_CTRL_CONST` = c11
  (`icss_constant_defines.inc:123`). c11 points at the executing core's own
  Control block: PRU0 `0x0002_2000`, PRU1 `0x0002_4000`.
  `[OBSERVED, TRM 91522–91530]`
  - Offsets come from `icss_cntl_regs.inc:40–48`: CONTROL 0x00, CYCLE_COUNT 0x0C, CTBIR1 0x24.
  - So the same code works on either core with no per-core address.
- Local data RAM: `ICSS_DMEM0_CONST` = c24 = local 0x0000_0n00
  (`icss_constant_defines.inc:138`; TRM 91610–91611).
  - Local address 0x0000 is "Data 8 KB RAM0" for PRU0 and "Data 8 KB RAM1"
    for PRU1. `[OBSERVED, TRM Table 6-62, 90637–90650]`
  - So c24 is the executing core's own data RAM, and results land there with
    no code change.
- The IEP0 DIGIO registers are shared by the whole ICSSG, not per core.
  `[OBSERVED, one instance per ICSSG in TRM 1091693–1091762]`
  - If PRU0 and PRU1 both run the benchmark, they write the same
    `DATA_OUT`/`DATA_OUT_EN` and corrupt each other's results. `[ASSUMPTION]`
  - So only one core may run the benchmark at a time (section 5).

### 2.3 Cycle counter
- CYCLECOUNT (CTRL+0x0C) counts while CONTROL bit 1 ENABLE and bit 3
  COUNTER_ENABLE are both 1. COUNTER_ENABLE resets to 0. `[OBSERVED, TRM 1018120–1018130, 1017651–1017661]`
- The count does not wrap. At 0xFFFFFFFF it stops and clears COUNTER_ENABLE.
  `[OBSERVED, TRM 1018126–1018128]` At 333 MHz that takes about 12.9 s. `[ASSUMPTION, arithmetic]`
- "The register can be cleared when the counter or PRU is disabled."
  `[OBSERVED, TRM 1018128–1018129]`

### 2.4 Clocks
- The user requires a PRU core clock of 333 MHz, and the IEP must run in sync
  with the core clock, bypassing the async bridge. `[OBSERVED, user statement]`
- `ICSSG_IEPCLK_REG[0] IEP_OCP_CLK_EN`:
  - 0 = iep_clk, async mode.
  - 1 = ICSSGn_CORE_CLK, sync mode: "async IEP bridge is bypassed. No
    transaction active when this bit get SET. It can only get CLR by a HW reset".
  - `[OBSERVED, TRM 1026509–1026522]`
- The repo symbol is `ICSS_CFG_IEPCLK .set 0x0030`
  (`source/firmware/common/icss_cfg_regs.inc:49`), accessed through
  `ICSS_CFG_CONST` (c4).
- Precedent: `examples/multicore_scheduler/firmware/am243x-lp/icss_g0_pru0_fw/ti-pru-cgt/pwm_toggle.asm:97–100`
  writes 1 to this register from PRU firmware.
- The core clock is set by `pruicss1.coreClk` in `example.syscfg`.
  - `pru_emif` and `spi_loopback` use `333333333`.
  - `iep_edio` syscfg files have no `coreClk` line. `[OBSERVED, grep]`
  - Agents must not edit `example.syscfg` (`docs_ai/task_create_project.md:166–167`).
    The user sets it in SysConfig. Action item AI-7.

### 2.5 Build and load facts
- Every core project builds the same `firmware/main.asm` (projectspec `<file path="../../../main.asm">`).
  No core define is needed, because the code is symmetric. `[OBSERVED, user decision]`
- The host app (`mcuplus/iep_edio_example.c:76–90`) currently loads firmware
  into PRU0, PRU1, RTU_PRU0/1 and TX_PRU0/1.
- `PRUICSS_loadFirmware` disables, writes, resets, then enables each core
  (`mcu_plus_sdk_am243x_12_01_00_33/source/drivers/pruicss/g_v0/pruicss_g_v0.c:1215–1270`).
  So every loaded core starts running.
- R30 is not initialized at reset. Initialize it before pinmux is applied.
  `[OBSERVED, TRM ~92494, via retrieve agent; not re-read]`
- Project makefile `SUPPORTED_PROCESSORS` is now `am243x am64x` (already
  edited). `examples/readme.md:105` stays as is: Y for am243x/am64x, Yport for
  the rest. Do not delete the other device directories.

---

## 3. Measurement method

A loopback measures output latency plus input latency together. These four
wired paths separate the comparisons:

| Path | Driver | Receiver | Result |
|---|---|---|---|
| A | PRU`<n>` GPO `GPO_A` | PRU`<n>` GPI `GPI_A` | T_gpo + T_gpi (reference) |
| B | PRU`<n>` GPO `GPO_B` | EDIO 30 (input) | T_gpo + T_edi |
| C | EDIO 28 (output) | PRU`<n>` GPI `GPI_C` | T_edo + T_gpi |
| D | EDIO 29 (output) | EDIO 31 (input) | T_edo + T_edi |

- C − A = T_edo − T_gpo, the output comparison.
- B − A = T_edi − T_gpi, the input comparison.
- D gives a consistency check: A + D should equal B + C.

`[ASSUMPTION]` This holds if each latency is the same whichever path it is
part of. Absolute latency for each path needs an oscilloscope, which is not
available. The user can check 1 s toggles with a multimeter (section 6).
`<n>` = the core that runs the benchmark (0 or 1, section 5).

**Swap test (S):** uses the D wire (29 ↔ 31).
- **S_fwd:**
  1. Start state: 29 drives low, 31 is HiZ.
  2. Before timing, write `DATA_OUT` bit 31 = 1. The pin is still HiZ, so
     this has no effect on the line.
  3. Timed: one `sbco` to `DATA_OUT_EN` sets 29 to HiZ and 31 to driven in
     the same write. Then poll `DATA_IN_RAW` bit 29 until it reads 1.
- **S_back:** the mirror of S_fwd.

`[ASSUMPTION]` One register write changes both enables in the same clock, so
the two drivers never fight.

**Pin assignment.** The values are arbitrary until the customer names their
EVM. `[OBSERVED, user statement]`
- Use `.set` constants: `GPO_A .set 0`, `GPI_A .set 1`, `GPO_B .set 2`,
  `GPI_C .set 3`, `EDIO_C_OUT .set 28`, `EDIO_D_OUT .set 29`,
  `EDIO_B_IN .set 30`, `EDIO_D_IN .set 31`.
- Rule: for any index i, the core's GPOi and GPIi cannot both be used, because they
  share one pad. `[OBSERVED, user statement; TRM 87171–87172]` The values above
  follow this rule.
- Action item AI-4.

**Timing method:**
- Read CYCLECOUNT before and after the operation being timed. Do not clear it
  inside a timed window.
- Re-arm the counter at the start of each batch, outside timed windows:
  write CONTROL with COUNTER_ENABLE = 0, write 0 to CYCLECOUNT, then write
  CONTROL with COUNTER_ENABLE = 1.
  - Use read-modify-write on CONTROL so ENABLE (bit 1) stays set.
  - This keeps each batch well under the ~12.9 s saturation limit. Note the
    limit in the code anyway: action item AI-5.
- Calibration (CAL): time two back-to-back CYCLECOUNT reads
  (`lbco t0` then `lbco t1`) at runtime. Store this as its own result record.
  Subtract CAL min from each sample.
  - Do not use the dev team's fixed `- 3`. It applies to their
    clear-then-read pattern, not to read → action → read. `[OBSERVED, user statement]`
- Statistics, following the dev team's reference macro (user-supplied):
  - 64-bit total with `add`/`adc`.
  - Min, with the starting value set to 0xFFFFFFFF.
  - Max.

---

## 4. Firmware design (`firmware/main.asm`)

### 4.0 Remove RTU_PRU0/1 and TX_PRU0/1 from the project
Scope: am243x-evm, am243x-lp, am64x-evm. Leave the other device directories
alone.
1. `git rm -r` the 12 tracked core directories:
   - `firmware/{am243x-evm,am243x-lp,am64x-evm}/icss_g0_{rtu_pru0,rtu_pru1,tx_pru0,tx_pru1}_fw`
   - Untracked `generated/` output under them goes too. Check with
     `git status` first.
   - These files are staged renames from `iep_dgio`, some with unstaged edits
     (status `RM`). If `git rm` refuses because of local modifications, show
     the user the message and ask before adding `-f`.
2. Delete the untracked build outputs:
   - `firmware/{am243x-evm,am243x-lp}/{rtupru0,rtupru1,txpru0,txpru1}_load_bin.h`
   - Also any matching files under `firmware/am64x-evm/` if they exist.
3. In the project `makefile`, remove the `rtu_pru*` and `tx_pru*` lines from
   the `am243x:` and `am64x:` targets (lines 100–103, 107–110, 164–167).
4. In `mcuplus/iep_edio_example.c`:
   - Remove the `#include <rtupru*/txpru*_load_bin.h>` block (lines 42–47).
   - Remove the RTU/TX `PRUICSS_loadFirmware` block (lines 81–90).
5. In `mcuplus/{am243x-evm,am243x-lp,am64x-evm}/r5fss0-0_freertos/ti-arm-clang/example.projectspec`,
   remove the `-I${WORKSPACE_LOC}/iep_edio_*_icss_g0_{rtu,tx}_pru*_fw_ti-pru-cgt`
   include lines (am243x-evm lines 41–44; same pattern in the others).
   - Check whether the projectspec has other RTU/TX references (for example
     project dependencies) and remove them too.
   - This edits a projectspec, not `example.syscfg`, so it is allowed.
6. Grep the project for `rtu|tx_pru|txpru` (case-insensitive) and confirm that
   only device directories outside the scope match.

### 4.1 Structure
- No core guard. The same code runs on PRU0 or PRU1. `[OBSERVED, user decision]`
  - Everything core-local goes through c11 (CTRL) and c24 (own data RAM), so
    nothing is per-core (section 2.2).
  - R30/R31 are the executing core's own GPO/GPI. `GPO_*`/`GPI_*` therefore
    refer to that core's pins (PRG0_PRU0_* or PRG0_PRU1_*), and the pinmux
    must match the chosen core.
- Init order:
  1. Zero registers. Initialize R30 to 0.
  2. Set `ICSS_CFG_IEPCLK` bit 0 = 1 (sync mode). It must come before any IEP access.
  3. Load DIGIO offset registers.
  4. Write `DIGIO_DATA_OUT` = 0.
  5. Write `DIGIO_EXP` = 0x3 (OUTVALID_OVR_EN | SW_DATA_OUT_UP), per TRM 108414–108418.
  6. Write `DIGIO_DATA_OUT_EN` with bits 30 and 31 = 1 (HiZ, inputs) and bits
     28 and 29 = 0 (driven). Leave bits [27:0] at the reset value 0.
  7. Clear the results area in local data RAM (c24).
  8. Wait for the inputs to settle at idle (bounded wait).
- `BENCH_SAMPLES .set 1024`. Run each case for rising and falling edges.
- After all cases, write a done marker and `halt`.
- `OUTPUT_UPDATE_MODE .set 0|1`:
  - 0 = write `EXP` once at init.
  - 1 = write `EXP` (SW_DATA_OUT_UP) after every `DATA_OUT` write, and include
    it in the timed window.
  - Default to 1, the safe choice. Store the mode in the results header.
    Action item AI-1.

### 4.2 Timed windows (keep every operand in a preloaded register)
- **A/B start:** `lbco t0` → `set`/`clr r30, r30, GPO_x` → poll → `lbco t1`.
- **C/D start:** `lbco t0` → `sbco &DATA_OUT_IMAGE, ICSS_IEP_CONST, OFF_DATA_OUT, 4`
  (plus `EXP` in mode 1) → poll → `lbco t1`.
  - Precompute the high and low `DATA_OUT` images. No read-modify-write is
    allowed inside the window.
- **GPI poll:** unroll 8 × `qbbs done?, r31, GPI_x` (or `qbbc` for a falling
  edge), then decrement a timeout counter and loop.
  - Resolution is 1 cycle except at the unroll boundary.
  - On timeout, add 1 to `n_timeout` and do not record a sample.
- **EDIO poll:** `lbco &r, ICSS_IEP_CONST, OFF_DATA_IN_RAW, 4` → `qbbs`/`qbbc` → timeout decrement → loop.
  - Resolution equals one loop period. Measure that period as its own result (4.3).
- **Between samples**, outside the window:
  1. Drive the idle level.
  2. Poll until the receiver reads idle, with a timeout.
  3. Wait a fixed gap of `GAP_CYCLES .set 1000`.
- Use macros for the repeated parts (`m_` prefix, `?` local labels).
- Give each macro a header with pseudo code, PEAK cycles, and the registers it modifies.

### 4.3 Results (local data RAM via c24, offset 0, little-endian 32-bit words)
- Header:
  - `magic` = 0xED10BE0C
  - `version` = 1
  - `samples` = BENCH_SAMPLES
  - `output_update_mode`
  - `done` (0 while running, 1 when finished)
- Then one record per case, in this order:
  - `CAL`
  - `A_rise`, `A_fall`
  - `B_rise`, `B_fall`
  - `C_rise`, `C_fall`
  - `D_rise`, `D_fall`
  - `S_fwd`, `S_back`
  - `COST_SBCO_DATA_OUT`
  - `COST_LBCO_DATA_IN_RAW`
  - `EDIO_POLL_PERIOD`
- Record layout, 6 words: `min, max, sum_lo, sum_hi, n_ok, n_timeout`.
  - Initialize `min` = 0xFFFFFFFF.
- The COST_* cases time a single access in a window, with no wire needed.
- Results are read with the CCS memory browser at the running core's data
  RAM: RAM0 for PRU0, RAM1 for PRU1. Printing from
  the host is optional: add it only if the user asks.

### 4.4 Starting register map (adjust as needed, and keep it in the file header)
```
r0-r1   scratch
r2      t0                r3   t1           r4   delta / sample
r5      timeout counter   r6   sample loop counter
r7      OFF_DATA_OUT      r8   OFF_DATA_OUT_EN
r9      OFF_DATA_IN_RAW   r10  OFF_EXP
r11     DATA_OUT image high      r12  DATA_OUT image low
r13     DATA_OUT_EN normal (28,29 driven; 30,31 HiZ)
r14     DATA_OUT_EN swapped (28,31 driven; 29,30 HiZ)
r15     current result record offset
r16-r21 accumulators: min, max, sum_lo, sum_hi, n_ok, n_timeout
r22     CAL min           r23  EDIO read value
r30     GPO               r31  GPI
```
No C code is linked, and the MAC (r25–r29) is not used.

---

## 5. Host side
- After section 4.0, the host loads PRU0 and PRU1 only.
- **Only one core may run the benchmark**, because both would drive the shared
  IEP0 DIGIO registers (section 2.2).
  - Add `#define BENCH_CORE PRUICSS_PRU0` near the top of
    `iep_edio_example.c`, with the comment "set to PRUICSS_PRU1 to run on PRU1".
  - Load and run firmware only on `BENCH_CORE`.
  - Do not load the other PRU. After `PRUICSS_init`, it stays disabled.
    `[ASSUMPTION]` Confirm this on hardware.
  - Keep `PRUICSS_initMemory` for the chosen core's data RAM.
  - `PRU1Firmware_0` is built from the same `main.asm`, so either array works.
    Pick the one that matches `BENCH_CORE` for clarity.
- Pinmux is a manual step for the user in SysConfig. Agents must not edit
  `example.syscfg`. The user must configure:
  - PRG0 PRU`<n>` GPO `GPO_A`, `GPO_B`: mux mode 0. `<n>` is the core chosen by `BENCH_CORE`.
  - PRG0 PRU`<n>` GPI `GPI_A`, `GPI_C`: mux mode 1.
  - `PRG0_IEP0_EDIO_DATA_IN_OUT28..31`.
  - `coreClk = 333333333`.
  - The ball names are in the datasheet, not the TRM.
- `[OBSERVED]` The pru-assembly skill mentions no SysConfig MCP tool. Its only
  MCP server is the pru-simulator's. No SysConfig MCP tool is available in this
  environment either.

---

## 6. Bring-up mode (multimeter, 1 s toggles)
`BRINGUP .set 0|1`. When it is 1, skip the benchmark and loop forever:
- Toggle the selected outputs every 1 s, so the pin is high for 1 s and low
  for 1 s. That is slow enough to watch the voltage change on a multimeter.
  `[OBSERVED, user requirement]`
  - 1 s = 333,333,333 cycles at 333 MHz.
  - Use `ldi32` to load `BRINGUP_DELAY_ITER .set 166666666` into a register.
    Then run a 2-cycle `sub`/`qbne` loop.
  - The `loop` instruction is not used, because its count range is OP(256)
    (cheat sheet line 49).
- `BRINGUP_SET .set 0|1|2`:
  - 0 = EDIO `DATA_OUT` bits [31:28], with `DATA_OUT_EN` [31:28] = 0 (all
    driven). Disconnect the loopback wires first.
  - 1 = `DATA_OUT` bits [3:0], to test AI-2.
  - 2 = GPO_A and GPO_B.
- The bring-up loop honors `OUTPUT_UPDATE_MODE`.
  - Mode 0: the pin toggles only if one `EXP` write at init is enough. This
    tests AI-1.
- On the multimeter, a working pin alternates between the low rail and the
  high rail once per second. A stuck pin holds steady. `[ASSUMPTION]`

---

## 7. Action items: put these in the code as `FIXME` and in the readme
- **AI-1.** `SW_DATA_OUT_UP`: is one write at init enough, or must it be
  written after every `DATA_OUT` write?
  - Test with bring-up mode, using `OUTPUT_UPDATE_MODE` 0 and then 1.
  - If 0 works, use mode 0 for benchmarks. Mode 1 adds the `EXP` write cost to
    path C/D.
- **AI-2.** Which `DATA_OUT`/`DATA_IN_RAW` bits map to the pins: [31:28] or
  [3:0]? The TRM is inconsistent (TRM 1103744). Test with bring-up sets 0 and 1.
- **AI-3.** Confirm that the direction of each EDIO pin can be set separately
  (`BIDI_MODE` note, TRM 1103430–1103442). Paths B and D test this.
- **AI-4.** The pin assignments are placeholders. Update them when the customer
  names the EVM, then update the SysConfig pinmux to match.
- **AI-5.** CYCLECOUNT saturates at 0xFFFFFFFF (~12.9 s at 333 MHz) and does
  not wrap. Each batch re-arms the counter. Do not let a batch run longer than
  the limit.
- **AI-6.** Check the CAL record on hardware.
  - `[ASSUMPTION]` It should be constant, because `lbco` from the core's own
    CTRL block is local.
  - If CAL max ≠ CAL min, report the spread as measurement uncertainty.
- **AI-7.** Set the PRU core clock to 333 MHz in SysConfig. Firmware assumes
  333 MHz only for the bring-up delay and in the cycle-to-ns comments.
- **AI-8.** The 1 s bring-up delay is based on a hand cycle count at 333 MHz.
  Check it against a stopwatch (by eye): 10 toggles should take about 10 s.
- **AI-9.** Choose a GPI/EDIO pad pull setting so that HiZ inputs do not float
  while a swap is in progress.
- **AI-10.** Confirm that the PRU not selected by `BENCH_CORE` stays disabled
  when it is not loaded. If it runs, it would fight over the shared IEP0 DIGIO
  registers.

---

## 8. Verification steps
1. **Lint:** run `lint_pru.py --openpru` on `main.asm`. Apply the warning
   rules from the pru-assembly skill.
2. **Build:** run `make -s pru` in the project directory, then
   `make -s pru DEVICE=am64x`. Paste the real output.
3. **MCU+ build:** run `make -s` in the project directory. If the SDK path in
   `imports.mak:82` does not match, report it. Do not change `imports.mak`
   without asking.
4. **Simulator** (`/home/a0226750local/git/pru-simulator_worktree/pru-simulator`):
   - Read `.claude/skills/pru-assembly/references/simulator.md` first.
   - The IEP model stops at 0x100, so DIGIO is not modelled: writes are
     ignored and reads return 0 (`perif/iep.py:27,154`). INTC is not modelled
     either.
   - Useful checks:
     - (a) The EDIO polls hit their timeouts and update `n_timeout`, without
       hanging.
     - (b) The results header and `done` are written.
     - (c) Path A, if the simulator's GPIO loopback can wire GPO_A to GPI_A.
       Check its readme.
   - A PASS proves nothing about the EDIO path. Say this in the report.
5. **Timing:** hand-count the cycles of each timed window and poll loop, and
   compare with simulator counts where they exist.
6. **Symmetry check:** build both the `icss_g0_pru0_fw` and `icss_g0_pru1_fw`
   projects, then confirm their `.out` text sections are identical:
   `cmp` the generated hex arrays, ignoring the array name. This shows that
   no code is specific to one core.
7. **Report:** what was done, what was verified (with output), what was
   skipped, and which FIXMEs remain.

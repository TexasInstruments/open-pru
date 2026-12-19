# Async 4-bit MCU Interface

## Introduction

PRU as host of an asynchronous 4-bit strobe/DIR/WAIT bus to an MCU, FPGA or
ASIC peripheral.

PRU0 moves data between a buffer pool in PRU-ICSS Shared RAM and the bus. Each
nibble takes one STROBE period of 50 ns low + 50 ns high at a 200 MHz PRU
clock, which gives 100 ns per nibble and 5 MB/s inside a burst. The R5F queues
write and read transfers as descriptors in a ring in Shared RAM. The PRU
validates each descriptor, runs it as one burst, and writes a per-descriptor
completion status.

The example has:

* `firmware/main.asm`: PRU0 assembly firmware: the dispatcher and the write
  and read bursts.
* `include/async4_if_abi.h`: the Shared RAM layout and status codes shared by
  the firmware and the host.
* `host_driver/async4_if.c`, `async4_if.h`: a portable C99 driver for the R5F.
* `firmware/am261x-lp/icss_m0_pru0_fw/ti-pru-cgt`: makefile and CCS project
  for AM261x LaunchPad PRU0.

Similar examples: `examples/pru_emif` (PRU as an EMIF client) and
`examples/LCD_interface` (PRU direct GPO at 200 MHz).

## Supported Combinations

| Processor | Board      | PRU core      |
| --------- | ---------- | ------------- |
| AM261x    | LP-AM261   | ICSS_M0 PRU0  |

Refer to open-pru/examples/readme.md > Supported processors per-project for
information about porting this project to other processors.

## Validated HW & SW

**This example has not been validated on hardware.** It has been run only in
a cycle-level PRU simulator model of the AM261x ICSSM PRU at 200 MHz, against
a time-based model of the peripheral (setup/hold, output delay, bus release,
random wait states). See [Validation status](#validation-status).

| Processor | Hardware | Software |
| --------- | -------- | -------- |
| AM261x    | None: not run on hardware | Simulator only. Build checked with PRU CGT 2.3.3 and MCU+ SDK am261x 11.00.00.29 (`make DEVICE=am261x`), on OpenPRU commit a5cceee8 |

## Overview

### Signals

| Signal  | Dir (PRU) | PRU0 pin (default) | Function |
| ------- | --------- | ------------------ | -------- |
| D[3:0]  | in/out    | R30[3:0] / R31[3:0] | data, low nibble of each byte first |
| STROBE  | out       | R30[4]             | one nibble per period; idles low |
| DIR     | out       | R30[5]             | 1 = write (PRU to device), 0 = read; also the direction pin of an optional transceiver |
| WAIT_N  | in        | R31[4]             | 0 = the device stretches the current STROBE high phase |

All bit numbers are in one place: the "Pin map" block at the top of
`firmware/main.asm`. D[3:0] must stay on bits 3..0, and STROBE and DIR must
stay in bits 4..7, because one `MOV R30.b0` changes STROBE, DIR and D in the
same cycle.

**Check the pins on your board.** Whether these PRU0 GPO/GPI signals reach the
LP-AM261 headers, and which pinmux each needs, has not been checked. Pin
routing is a manual SysConfig step for the host application.

### Timing (200 MHz PRU clock, all phases 10 cycles)

```
            |<- 50 ns ->|<- 50 ns ->|<- 50 ns ->|<- 50 ns ->|
STROBE  ____/-----------\___________/-----------\_____ ...
                        ^ fall                  ^ fall
            ^ rise (write: device samples D)
Write D  ==X  nibble 0 (low)   X  nibble 1 (high)  X ...   PRU drives D for the whole low phase
Read  D  ------< valid >---------< valid >---------- ...   device drives after the rise,
                     ^ PRU samples, RD_SAMPLE_CYC cycles after the rise
```

* **Write:** the PRU puts the nibble on D in the same cycle as the STROBE fall,
  so D is stable for the whole 50 ns low phase. The device samples D on the
  STROBE rising edge. D changes again 50 ns after the rise.
* **Read:** the device drives the nibble after the STROBE rising edge. The PRU
  reads R31 `RD_SAMPLE_CYC` cycles after the rise (default 9, the last cycle
  of the high phase). With a 2-cycle input synchroniser, that reads the pins
  35 ns after the rise. The device must keep the nibble valid until at least
  50 ns after the rise (the STROBE fall).
* **WAIT_N:** the PRU polls WAIT_N once per cycle at the end of every high
  phase and keeps STROBE high while it is 0. The poll is the last cycle of the
  high phase in a write, and the cycle just before the sample in a read. With
  a 2-cycle input synchroniser, the latest time after the STROBE rise at which
  the device may pull WAIT_N low and still have that phase stretched is
  **35 ns for a write and 30 ns for a read** (simulator; 5 ns less if the real
  input path has one more cycle of latency). For a stretched read phase, the
  nibble must be valid on D no later than WAIT_N returns high; the PRU samples
  one cycle (5 ns) after it sees WAIT_N high. While WAIT_N is low the PRU
  checks it every 3 cycles (15 ns), so a stretched phase ends up to 15 ns after
  WAIT_N returns high.
* **WAIT_N timeout:** if WAIT_N stays low for `WAIT_TIMEOUT_US` (default
  100 us), the PRU ends the burst: STROBE low, DIR = read, D pads HiZ. The
  descriptor completes with `ASYNC4_ST_ERR_WAIT` and the PRU serves the next
  one. A partly transferred buffer is not retried. `WAIT_TIMEOUT_US = 0` waits
  forever.
* **Bursts:** each descriptor is one burst in one direction. STROBE stays low
  between bursts. The first low phase of a burst is at least 50 ns.

### Tri-state discipline

D[3:0] is shared by both sides. The firmware never lets both drive it.

**`EXT_XCVR = 0` (default): shared PRU pads.** The D pads are tri-stated with
IEP `DIGIO_DATA_OUT_EN` (PRU local address 0x0002_E314; 1 = HiZ, 0 = drive).
The firmware writes 0x0000_000F (D HiZ) or 0x0000_0000 (D driven); all other
bits are written 0.

* Before a read burst (write -> read): DIR = 0, `DATA_OUT_EN` = 0xF, then the
  first STROBE rise `OE_CYC` cycles after the SBBO.
* Before a write burst (read -> write): the first nibble and DIR = 1 are set
  in R30 while the pads are still HiZ. `OFF_CYC` cycles later, `DATA_OUT_EN`
  = 0x0. The first STROBE rise follows `DRV_CYC` cycles after that SBBO.
* At start-up the firmware sets DIR = 0 and the D pads HiZ.

**`EXT_XCVR = 1`: external transceiver.** There are no DIGIO writes. DIR
steers the transceiver. The first STROBE rise is `DRV_CYC` cycles after DIR
goes to write and `OE_CYC` cycles after DIR goes to read. The transceiver's
DIR-to-output-enable time must be no shorter than the device's release time
(T_OFF), because DIR switches both at once.

The gaps are build constants, rounded up to whole cycles:

| Constant  | Formula                              | Default (200 MHz) |
| --------- | ------------------------------------ | ----------------- |
| `OE_CYC`  | (T_OE_NS + TA_MARGIN_NS) x CLK_MHZ / 1000 | 5 cycles = 25 ns |
| `OFF_CYC` | (T_OFF_NS + TA_MARGIN_NS) x CLK_MHZ / 1000 | 5 cycles = 25 ns |
| `DRV_CYC` | (T_OE_NS + T_SU_NS + TA_MARGIN_NS) x CLK_MHZ / 1000 | 7 cycles = 35 ns |

### Build options

Pass them with `-D` (for example `DFLAGS += -DEXT_XCVR=1` in the core
makefile, or the CCS compiler options). The header of `firmware/main.asm`
describes each one.

| Option          | Default | Meaning |
| --------------- | ------- | ------- |
| `EXT_XCVR`      | 0       | 0: shared pads, tri-stated with DIGIO_DATA_OUT_EN. 1: external transceiver on DIR |
| `CLK_MHZ`       | 200     | PRU clock; only used to turn ns into cycles |
| `T_OE_NS`       | 20      | DATA_OUT_EN write (or DIR edge) to the pads changing state |
| `T_OFF_NS`      | 20      | DIR -> write to the device releasing D |
| `T_SU_NS`       | 10      | device setup time before the STROBE rise |
| `TA_MARGIN_NS`  | 5       | margin added to every turnaround gap |
| `RD_SAMPLE_CYC` | 9       | read sample cycle in the high phase, 2..9 |
| `MAX_LEN`       | 4096    | largest descriptor length in bytes |
| `HOST_IRQ`      | 0       | 1: an R31 event after every completion |
| `HOST_IRQ_EVT`  | 2       | R31 event number (system event 16 + n) |
| `WAIT_TIMEOUT_US` | 100   | longest WAIT_N stretch of one phase before the burst is aborted; 0 = no limit |

The assembler stops with an error if `RD_SAMPLE_CYC` is outside 2..9, if a
turnaround gap is too short for the fixed code path, if `MAX_LEN` is
outside 1..`ASYNC4_POOL_SIZE`, if `WAIT_TIMEOUT_US` is outside 0..1000000, or
if the ring and the pool (plus the one byte the write burst reads ahead) do
not fit in the 32 KB Shared RAM in that order.

### Host interface (Shared RAM)

`include/async4_if_abi.h` has the layout. In short:

* 0x0000 head (host), 0x0004 tail (PRU), 0x0008 firmware ID (PRU),
  0x0010 a 16-entry descriptor ring, 0x0200 a 16 KB data pool.
* Descriptor: `cmd`, `len`, `buf_offset`, `seq`, `status`.
* The PRU checks `len` (1..`MAX_LEN`), `buf_offset + len` (inside the pool)
  and `cmd`. A bad descriptor completes with an error status
  (`ASYNC4_ST_ERR_LEN`, `_RANGE` or `_CMD`) and does not touch the bus. A
  burst aborted by the WAIT_N timeout completes with `ASYNC4_ST_ERR_WAIT`.
* On completion, the PRU writes `status = (seq << 16) | code` and then
  advances tail. The host detects completion from the status word of its own
  descriptor, so polling late (after later descriptors have completed) still
  works.
* The firmware sets `CTPPR0.c28_pointer` = 0x0100 before its first C28 access,
  so that C28 points at Shared RAM (0x0001_0000). The reset value 0 would
  point C28 at the PRU's own Data RAM.

**Start-up order:** call `Async4If_init()` (head = tail = 0, statuses
cleared) **before** loading and starting PRU0. The PRU resumes at the tail
value it finds and never resets it. `Async4If_isRunning()` returns 1 once the
firmware has written its ID.

Host driver usage:

```c
Async4If_Handle h;
Async4If_Ticket t;

Async4If_init(&h, sharedRamBase);           /* before the PRU starts */
/* ... load and run PRU0 ... */
memcpy((void *)Async4If_pool(&h), txData, 64);
if (Async4If_submit(&h, ASYNC4_CMD_WRITE, 0, 64, &t) != ASYNC4_IF_OK)
{
    /* ring full (ASYNC4_IF_E_FULL): t is not valid; wait and retry */
}
else if (Async4If_wait(&h, &t, 1000000U) != (int32_t)ASYNC4_ST_OK)
{
    /* error status, ASYNC4_IF_E_TIMEOUT or ASYNC4_IF_E_STALE */
}
```

**Stopping and restarting PRU0:**

* Stop PRU0 only when the ring is empty (all tickets complete, tail ==
  head). The PRU then waits in its dispatcher with the bus idle: STROBE low,
  DIR = read, D pads HiZ. Halting it inside a burst leaves STROBE, DIR and, in
  a write, the D pads in their last state; the firmware cannot change the pins
  after it is halted. If you must halt it mid-burst, put the bus pins in a safe
  state from the host (for example pinmux them as inputs, or disable the
  transceiver) before the device can drive D.
* Call `Async4If_reset()` (or `Async4If_init()`) before every restart. The PRU
  resumes at the tail it finds. If it was halted after a bus transfer but
  before it advanced tail, a restart without re-initialising the ring runs
  that descriptor again, so the device would see that write twice.
  `Async4If_reset()` also keeps the driver's submission count running, so a
  ticket issued before the restart polls as `ASYNC4_IF_E_STALE` instead of
  matching a new transfer in the same slot.
* A device that holds WAIT_N low no longer blocks the ring: the WAIT_N timeout
  aborts the burst (see Timing). With `WAIT_TIMEOUT_US = 0` the host can only
  detect it with `ASYNC4_IF_E_TIMEOUT` from `Async4If_wait()` and must halt the
  PRU as above.

**Stale tickets:** the descriptor carries a 16-bit sequence number, but the
driver keeps a 32-bit count, so `Async4If_poll()` returns `ASYNC4_IF_E_STALE`
for any ticket whose slot has been reused, however many submissions ago.

The driver uses only C99 and a `dmb` barrier. Map the Shared RAM as Device or
Strongly-ordered memory in the R5F MPU.

### Simulator results (not hardware)

| Quantity | Value |
| -------- | ----- |
| Cycles per STROBE phase | 10 (50.0 ns), write and read, first and last nibble, across loop back-edges |
| Spare cycles per phase, write | 8 / 8 / 0 / 7 (low nibble low, high; high nibble low, high) |
| Spare cycles per phase, read | 3 / 7 / 8 / 7 |
| Sustained write, 1 / 16 / 256-byte descriptors | 2.35 / 4.67 / 4.98 MB/s |
| Sustained read, 1 / 16 / 256-byte descriptors | 2.82 / 4.77 / 4.98 MB/s |
| Dispatcher overhead per descriptor | 225 ns (write), 155 ns (read) |
| Last STROBE fall to first rise, write -> read / read -> write | 220 / 310 ns (`EXT_XCVR = 0`), 225 / 325 ns (`EXT_XCVR = 1`) |
| Read sample margin (setup / hold at the pins) | 25 / 20 ns; 20 / 15 ns worst case with the sample instant moved by one cycle |
| Latest WAIT_N assertion after the STROBE rise | 35 ns (write), 30 ns (read) |

At 225 MHz and 250 MHz the same code gives 44.4 ns and 40.0 ns phases. The
nearest phase lengths to 50 ns are 11 cycles (48.9 ns) at 225 MHz, and 12 or
13 cycles (48 or 52 ns) at 250 MHz; both need one more NOP per phase.

## Validation status

Validated in simulation only:

* 10 000 random bytes in mixed write and read descriptors, for both
  `EXT_XCVR` values, with no wait states and with wait states on 10 % of the
  phases: 0 data mismatches, 0 bus contention, 0 floating samples, 0
  setup/hold violations.
* Bad descriptors complete with an error status and make no STROBE edges.
* WAIT_N held low at each of the five WAIT_N polls (three in the write burst,
  two in the read burst, both `EXT_XCVR` values): the burst ends within 0.1 us
  after `WAIT_TIMEOUT_US` (tested with 5 us and the default 100 us), the bus is
  left idle with no contention, the descriptor completes with
  `ASYNC4_ST_ERR_WAIT`, and the next descriptor runs with 10-cycle phases. With
  `WAIT_TIMEOUT_US = 0`, a 20 us stretch completes normally. The timing
  figures above are unchanged by the timeout, because a poll that sees WAIT_N
  high is still one cycle.
* Broken variants are caught: no HiZ write (contention), one NOP too many
  (55 ns phases), no CTPPR0 write (the ring is never served), T_OE of 40 ns
  with the default gaps (contention and a floating sample), and a device
  output delay past the sample point (wrong data).

**Assumptions (not measured):**

* `DIGIO_DATA_OUT_EN` bits 0..3 tri-state the pads of PRU0 GPO0..3, and GPI0..3
  read the same pads while they are HiZ. On LP-AM261, only bit 0 / GPO0 has
  been measured: the pad starts driving about 20 ns after the SBBO. The TRM
  lists the EDIO outputs as not mapped to device I/O and does not describe
  this pad tri-state.
* The pads turn off as fast as they turn on (T_OE_NS for both directions).
* The device releases D within T_OFF_NS (default 20 ns) of DIR going to
  write. This value is not known for a real device.
* The PRU input path is a 2-cycle synchroniser. The margins above are also
  given with the sample point one cycle earlier or later.
* `DIGIO_DATA_OUT_EN` bits other than 0..3 are written 0 (driven).
* The `DIGIO_DATA_OUT_EN` offset (IEP base + 0x314) is taken from the ICSSG IEP
  register map; the AM261x TRM text does not include an IEP register table.
  The TRM's DIGIO output procedure also sets `IEP_DIGIO_EXP_REG` (OUTVALID_OVR_EN,
  SW_DATA_OUT_UP); this firmware does not, and only uses the output enable.
* The write burst's high-nibble low phase has no spare cycle (budget 8 / 8 / 0 / 7).
  It assumes a 1-byte LBBO from Shared RAM takes 3 cycles. If it takes one more
  on silicon, that phase becomes 55 ns.
* If bits 1..3 do not tri-state their pads, use `EXT_XCVR = 1` with an external
  transceiver.

## Steps to Run the Example

1. Wire the four data lines, STROBE, DIR and WAIT_N between the LP-AM261 and
   the peripheral, and set the pinmux of those PRU0 pins in the host
   application's SysConfig (manual step; not provided).
2. Build the PRU0 firmware (`make` in this directory, or import
   `example.projectspec` in CCS). Add `-D` options for the build options you
   need.
3. In the R5F application: call `Async4If_init()` with the R5F address of the
   PRU-ICSS Shared RAM, then load and run PRU0 (for example with the PRUICSS
   driver), then check `Async4If_isRunning()`.
4. Submit transfers with `Async4If_submit()` and wait for them with
   `Async4If_poll()` or `Async4If_wait()`. For a read, the data is in the pool
   at `buf_offset` once the status is `ASYNC4_ST_OK`.
5. With `HOST_IRQ = 1`, map the PRU system event 16 + `HOST_IRQ_EVT` to an R5F
   interrupt through the PRU-ICSS INTC (manual step).

An R5F example application (`mcuplus/`) is not included yet.

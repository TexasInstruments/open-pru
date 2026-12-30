# PRU I2C Master

## Introduction

This project implements an I2C master (controller) in PRU firmware. A PRU core
bit-bangs SCL and SDA with an IEP-timed state machine, and a host core (here an
R5F core running NORTOS) controls the bus through commands and data buffers in
the PRU data RAM. The R5F example in `mcuplus/` loads the firmware, writes a
few bytes to an I2C target, reads them back and prints PASS or FAIL together
with the response code of the PRU firmware for every transfer.

The project contains:

* `firmware/`: PRU assembly firmware (`pru_i2c_main.asm`), the memory interface
  header (`pru_i2c_interface.h`) and a CCS/makefile project for PRU0 and PRU1
  of ICSSM0.
* `mcuplus/`: R5F host code. `pru_i2c_example.c` is the common host logic,
  `mcuplus/am261x-lp/r5fss0-0_nortos/` holds `main.c`, `example.syscfg` and
  the CCS/makefile project.

# Supported Combinations

 Parameter      | Value
 ---------------|-----------
 ICSSM          | ICSSM0 - PRU0, PRU1 (firmware). The R5F example runs the firmware on ICSSM0 PRU1
 Toolchain      | pru-cgt (PRU firmware), ti-arm-clang (R5F)
 Board          | am261x-lp
 Example folder | examples/pru_i2c/

For all other devices and boards see the section "Supported processors
per-project" in the [examples readme](../readme.md). Only the AM261x-LP has
build infrastructure for this project; building for any other device prints
"does not have a build option" and builds nothing.

# Validated HW & SW

The R5F example has run on an AM261x-LP against the on-board EEPROM, see
below. The PRU firmware has also run on an LP-AM263 (AM263x) board.

 Item                       | Version
 ---------------------------|-----------
 Build: MCU+ SDK            | AM261x MCU+ SDK 11.00.00.29
 Build: PRU compiler        | ti-cgt-pru 2.3.3
 Build: R5F compiler        | ti-cgt-armllvm 4.0.4.LTS
 Build: SysConfig           | 1.26.0
 Hardware run (AM261x-LP)   | PRU1 firmware, AM261x MCU+ SDK 11.00.00.29, ti-cgt-armllvm 4.0.1.LTS
 Hardware run (LP-AM263)    | PRU1 firmware, AM263x MCU+ SDK 26.01.00.08, ti-cgt-armllvm 4.0.4.LTS, SysConfig 1.28

AM261x-LP run: the example ran at the "400 kHz" setting (about 368 kHz,
computed, not measured) with PR0_PRU1_GPIO18/19 (J1.4/J1.3) wired to the
I2C0 bus of the board (J1.9 SCL, J1.10 SDA) and the board's I2C0 pull-ups, no
external resistors. The on-board CAT24M01 EEPROM answered at 0x50 (2-byte
memory address). The write / read back / compare of the example at offset
0x0400 passed with both pin control modes (`ICSS_I2C_USING_GPIO_BIDI_MODE` 0
and 1, see "Open-drain bus and clock stretching").

LP-AM263 run: the PRU firmware at commit 8f4c1c2c ran at 100 kHz and at the
"400 kHz" setting (367.6 kHz with the 200 MHz IEP clock and the 0.68 us tick
floor). It passed these tests against the on-board CAT23M01 EEPROM and TPIC2810
LED driver, with the MCU I2C1 controller reading back every PRU transfer:

* address probe: ACK at 0x61/0x52/0x53, NACK at 0x10/0x21
* a 16-byte EEPROM read that matches the MCU I2C1 read
* TPIC2810 register writes, read back by the MCU
* an 8-byte EEPROM write and restore, each read back by the MCU

Later commits add the selector-to-increment fallback, which the R5F application
does not use because it always writes the IEP increment, and the tick restart
on the SCL rise (see "Open-drain bus and clock stretching"). The tick restart
has been checked in simulation and is part of the AM261x-LP run above; it has
not run on the LP-AM263.

The only firmware change for that board was the AM263x `ICSSM_PRUx_GPIO_OUT_CTRL`
addresses (MSS_CTRL `0x50D00824`/`0x50D00828`). That change and the AM263x
projects are not part of this project yet. No waveforms were captured, and only
one PRU instance ran at a time.

# How it works

## PRU <-> host memory interface

The host core talks to the firmware through PRU data RAM. The two global
words (IRQ register and frequency) are always in DMEM0, for PRU0 and PRU1
alike: the firmware reads them through `ICSS_DMEM0_CONST`. The instance block
and the TX/RX buffers are in the data RAM of the core that runs the firmware
(PRU0 -> DMEM0, PRU1 -> DMEM1), at local address 0x100. All offsets and bit
definitions are in
[firmware/pru_i2c_interface.h](firmware/pru_i2c_interface.h), the host code
includes that header instead of repeating the values.

 Offset            | Size | Name                                   | Description
 ------------------|------|----------------------------------------|-------------
 DMEM0 0x0008      | u8[4]| `IRQ_COMMON_REGISTER_OFFSET`           | Shared by both cores. One u8 flag per instance at `IRQ_COMMON_REGISTER_OFFSET + <instance id>` (0..3): **set to 1 by the PRU** when a response is ready and **cleared to 0 by the host** to acknowledge it. Each side writes only its own byte, so two instances cannot lose each other's flag. The PRU does not accept the next command until the flag is cleared.
 DMEM0 0x000C      | u16  | `I2C_BUS_FREQUENCY_OFFSET`             | Shared by both cores. Bus frequency selector: `ICSS_I2C_100KHZ_FREQ` (3), `ICSS_I2C_400KHZ_FREQ` (2), `ICSS_I2C_1MHZ_FREQ` (1). Any other value sends the firmware into an error loop.
 DMEM0 0x000E      | u16  | `I2C_BUS_FREQUENCY_OFFSET` + 2         | IEP compare increment per state tick (4 ticks per SCL period), a multiple of the IEP DEFAULT_INC (5). See "Bus frequency" below.
 own DMEM 0x0100   |      | `ICSS_I2C_INSTANCE0_ADDR`              | Start of the instance 0 block (offsets below are relative to it)
 + 0x08            | u16  | `ICSS_I2C_COMMAND_OFFSET`              | Response of the PRU (`COMMAND_SUCCESS` 0x0500, `ADDRESS_ACKNOWLDEGE_FAILED`, `DATA_ACKNOWLDEGE_FAILED`, `INVALID_DATA_COUNT`, `TIME_OUT_ERROR` (SCL held low too long), `PEC_ERROR`, `INVALID_COMMAND`, ...)
 + 0x0A            | u16  | `ICSS_I2C_COMMAND_OFFSET` + 2          | Command from the host (`ICSS_I2C_SETUP_CMD`, `ICSS_I2C_TX_CMD`, `ICSS_I2C_RX_CMD`, `ICSS_SMBUS_*_CMD`, ...). The PRU clears it when it raises the response.
 + 0x94 / + 0x95   | u8   | `ICSS_I2C_BUF_OFFSET`                  | TX / RX FIFO size
 + 0x98            | u16  | `ICSS_I2C_CNT_OFFSET`                  | Number of bytes to transfer, 1..255 (I2C) or the block write length; after an SMBus block read, the byte count the target sent
 + 0xA4            | u32  | `ICSS_I2C_CON_OFFSET`                  | Configuration: bit 15 module enable, bit 10 master (must be 1), bit 8 10-bit addressing, bit 6 SMBus PEC, bit 5 reserved, bit 4 NACK the last read byte, bit 1 send STOP, bit 0 send START (bits 4, 1 and 0 apply to I2C transfers; SMBus always sends START/STOP and NACKs the last byte)
 + 0xAC            | u16  | `ICSS_I2C_SA_OFFSET`                   | 7-bit target address
 + 0xD8 / + 0xD9   | u8   | `ICSS_I2C_PRU_PIN_OFFSET`              | SCL / SDA pin: the bit number in R30 (output) and R31 (input)
 + 0xE0            | u8   | `ICSS_I2C_PRU_CMD_CODE_OFFSET`         | SMBus command code (for quick command, bit 0 is the R/W bit)
 + 0xE4            | u8   | `ICSS_I2C_PRU_INST_ID_OFFSET`          | Instance id, the byte used in the shared IRQ register. The example uses the core number, so a PRU0 and a PRU1 instance do not collide.
 + 0xE8            | u16  | `ICSS_I2C_SCL_TIMEOUT_OFFSET`          | Clock stretching limit in state machine ticks (4 per SCL period); 0 = wait indefinitely. The example uses the SMBus 25 ms.
 + 0xFE / + 0xFF   |      | (reserved)                             | Used by the firmware to stage the SMBus command code and block count
 + 0x100 (0x0200)  | 256 B| `ICSS_I2C_INSTANCE0_TX_MEM`            | TX buffer
 + 0x200 (0x0300)  | 256 B| `ICSS_I2C_INSTANCE0_RX_MEM`            | RX buffer

The PRU also raises INTC system event SRSR1 bit 20 (PRU0) or bit 21 (PRU1)
(`ICSS_I2C_INTC_PRU0_BIT_VAL`, `ICSS_I2C_INTC_PRU1_BIT_VAL`) when it sets the
IRQ flag. The R5F example does not use this interrupt, it polls the IRQ flag
in the data RAM with a timeout. An interrupt can be added with the
`PRUICSS_intcInit()` / `PRUICSS_registerIrqHandler()` APIs.

## Sequence

1. **Configure, then start the PRU.** The firmware reads the frequency words
   (0x0C) once while it boots, and `PRUICSS_loadFirmware()` starts the core.
   So the host stops the core, clears the data RAM, writes the frequency words
   and the instance 0 block (pins, instance id, FIFO sizes, `CON` with module
   enable, master, START, STOP and NACK), and only then loads the firmware.
2. **Setup.** Write `ICSS_I2C_SETUP_CMD`, wait for the IRQ flag, check that the
   response is `COMMAND_SUCCESS`, clear the IRQ flag.
3. **Transfers.** For each transfer write the target address and the byte
   count (and the data into the TX buffer for a write), then write
   `ICSS_I2C_TX_CMD` or `ICSS_I2C_RX_CMD`. Wait for the IRQ flag, read the
   response (and the RX buffer for a read), clear the IRQ flag.

The demo uses an EEPROM-style target (default: the CAT24M01 at 0x50 on the
AM261x-LP I2C0 bus) that takes a memory address followed by data. The address
is `PRU_I2C_TARGET_REG_LEN` bytes, MSB first (2 for the CAT24M01, 1 for small
EEPROMs such as a 24C02):

1. write `[address, d0, d1, d2, d3]` (default address 0x0400)
2. wait 10 ms for the internal write cycle of the target
3. write `[address]` (STOP is sent, the target keeps its address)
4. read 4 bytes and compare them with what was written

The address length must match the target. With a 1-byte address, a CAT24M01
takes the first data byte as the low address byte and stores the rest there,
so the read back does not match.

## SMBus

The SMBus commands use the same buffers. Write the target address (`SA`), the
command code (+0xE0) and, for writes, the data into the TX buffer, then write
the command:

 Command                        | On the bus                              | Host input              | Result
 -------------------------------|-----------------------------------------|-------------------------|--------
 `ICSS_SMBUS_QUICK_CMD`         | S addr+R/W P                            | R/W = command code bit 0 | -
 `ICSS_SMBUS_SEND_BYTE_CMD`     | S addr+W cmd P                          | cmd                     | -
 `ICSS_SMBUS_RECEIVE_BYTE_CMD`  | S addr+R data P                         | -                       | RX[0]
 `ICSS_SMBUS_WRITE_BYTE_CMD`    | S addr+W cmd TX[0] P                    | cmd, TX[0]              | -
 `ICSS_SMBUS_READ_BYTE_CMD`     | S addr+W cmd Sr addr+R data P           | cmd                     | RX[0]
 `ICSS_SMBUS_WRITE_WORD_CMD`    | S addr+W cmd low high P                 | cmd, TX[0] low, TX[1] high | -
 `ICSS_SMBUS_READ_WORD_CMD`     | S addr+W cmd Sr addr+R low high P       | cmd                     | RX[0] low, RX[1] high
 `ICSS_SMBUS_BLOCK_WRITE_CMD`   | S addr+W cmd N TX[0..N-1] P             | cmd, count = N (1..253, 252 with PEC) | -
 `ICSS_SMBUS_BLOCK_READ_CMD`    | S addr+W cmd Sr addr+R N data[N] P      | cmd                     | count = N, RX[0..N-1]

With PEC enabled (`CON` bit 6), writes end with the PEC byte and reads check
the target's PEC (`PEC_ERROR` if it does not match). Quick command has no PEC.
SMBus uses 7-bit addresses only.

## Open-drain bus and clock stretching

The firmware never drives SCL or SDA high. It keeps both R30 bits at 0 and
switches each line with its bit in the `ICSSM0_PRUx_GPIO_OUT_CTRL` register of
MSS_CTRL (PRU0 at 0x50D00810, PRU1 at 0x50D00814): 1 = output disabled, so the
pull-up takes the line high, 0 = driven low. Both pads therefore need the input path
("rx" in SysConfig) and a pull-up. The R5F example sets both
`OUTDISABLE` bits (released) before it starts the PRU. The firmware selects
the register of the core it is built for (`-DPRU0` / `-DPRU1`, and `-DICSSM1`
for ICSSM1).

MSS_CTRL is write-locked, and writes to a locked partition are dropped
without an error. The R5F example unlocks it
(`SOC_controlModuleUnlockMMR(SOC_DOMAIN_ID_MAIN, MSS_CTRL_PARTITION0)`) before
it starts the PRU and leaves it unlocked, because the firmware writes
`GPIO_OUT_CTRL` on every edge. Without the unlock nothing moves on the bus:
the first transfer fails with `ADDRESS_ACKNOWLDEGE_FAILED`.

### Bidirectional (EDIO) pin mode, AM261x

**What it is.** Each PRU GPIO pad has an output enable. By default the
output enable of `PR0_PRUx_GPIO<n>` comes from bit n of
`ICSSM0_PRUx_GPIO_OUT_CTRL` in MSS_CTRL, a register outside the ICSS, so every
SCL/SDA edge is a store from the PRU over the interconnect to MSS_CTRL. On the
AM261x, MSS_CTRL `CTRLMMR_ICSSM0_CTRL0` (PRU0) / `CTRLMMR_ICSSM0_CTRL1` (PRU1)
has a `GPM_BIDI` field, one bit per pin. When the bit of a pin is set, the pad
takes its output enable from bit n of the IEP `DIGIO_DATA_OUT_EN` register
instead (the EDIO "data out enable", as on the AM64x PRU_ICSSG, see
`CTRLMMR_ICSSG0_CTRL0/1` in the AM64x TRM). The IEP is inside the ICSS, so a
pin change becomes a local store, with less latency than the MSS_CTRL store.
R30 still holds 0 and R31 still reads the pad, so the open-drain scheme and
the firmware state machine do not change, only the register address.

**Device support.** Bidi mode is **AM261x only**. The AM263x and AM263Px
have no `GPM_BIDI` field in MSS_CTRL, so on those devices only mode 0
(`GPIO_OUT_CTRL`, at MSS_CTRL `0x50D00824`/`0x50D00828` there) can be used.

`ICSS_I2C_USING_GPIO_BIDI_MODE` in
[firmware/pru_i2c_interface.h](firmware/pru_i2c_interface.h) selects the
register the firmware writes on every edge. The header is shared, so the
firmware and the R5F example always use the same mode; rebuild both after
changing it.

 `ICSS_I2C_USING_GPIO_BIDI_MODE` | Firmware writes                          | R5F setup                                                                 | Devices
 --------------------------------|------------------------------------------|---------------------------------------------------------------------------|---------
 0 (default)                     | MSS_CTRL `ICSSM0_PRUx_GPIO_OUT_CTRL`     | releases the pins in `GPIO_OUT_CTRL`, leaves MSS_CTRL unlocked            | AM261x
 1                               | IEP `DIGIO_DATA_OUT_EN`, local to the ICSS | releases the pins in `DIGIO_DATA_OUT_EN`, sets them in `GPM_BIDI` of MSS_CTRL `CTRLMMR_ICSSM0_CTRL0` (PRU0) / `CTRL1` (PRU1), then locks MSS_CTRL again | AM261x only

Both registers use the same polarity (1 = released). In mode 1 the pads of
the pins set in `GPM_BIDI` take their output enable from the IEP instead of
`GPIO_OUT_CTRL`, so a pin change is a store inside the ICSS instead of a
store to MSS_CTRL. The gain per edge has not been measured.

* `GPM_BIDI` keeps its value across a CCS reload or a core reset; only a
  power cycle clears it. After a run in mode 1, a mode 0 build shows no
  activity on SCL/SDA and fails with `ADDRESS_ACKNOWLDEGE_FAILED` until the
  board is power cycled (or the bits are cleared in `CTRLMMR_ICSSM0_CTRLx`).
* `DIGIO_DATA_OUT_EN` is shared by both PRU cores. A second instance on the
  other core must not write it without coordinating with the first.

After releasing SCL the firmware waits until SCL reads high, and then restarts
its tick from that moment. Targets can stretch the clock by any amount up to
`ICSS_I2C_SCL_TIMEOUT_OFFSET`. SCL stays high for two ticks after it really
rose, and a stretch adds no delay beyond its own length. This has two
consequences:

* The SCL period grows by the rise time of the line, so strong pull-ups give a
  faster bus. In simulation the "400 kHz" setting runs at 364 kHz with an ideal
  line and at 331 kHz with a 300 ns rise time.
* A PRU core can run only one I2C instance, because it does not return to its
  scheduler while it waits.

# Pin assignment (AM261x-LP)

 Signal | PRU GPIO (R30/R31 bit) | SoC pad            | BoosterPack | Direction
 -------|------------------------|--------------------|-------------|----------
 SCL    | PR0_PRU1_GPIO18 (18)   | GPIO120 (ball C19) | J1.4        | open-drain (rx enabled), internal pull-up enabled
 SDA    | PR0_PRU1_GPIO19 (19)   | GPIO119 (ball C18) | J1.3        | open-drain (rx enabled), internal pull-up enabled

The bit numbers are set with `PRU_I2C_SCL_PIN` and `PRU_I2C_SDA_PIN` in
`mcuplus/pru_i2c_example.c`. The pads are configured in
`mcuplus/am261x-lp/r5fss0-0_nortos/example.syscfg`. The firmware uses one
number per signal for both the R30 output bit and the R31 input bit, so the
GPO and GPI have to be the same `PR0_PRU1_GPIO<n>` pin. If you change a pin,
change it in both files.

Why PRU1: on the AM261x-LP none of the `PR0_PRU0_GPIOx` (ICSSM0 PRU0) signals
is routed to the BoosterPack headers, they are used by the on-board Ethernet
PHY 0 (RGMII2). `PR0_PRU1_GPIO17`, `GPIO18` and `GPIO19` are routed to
J2.17, J1.4 and J1.3. The firmware itself is built for both PRU0 and PRU1.
To run it on PRU0 set `PRU_I2C_PRU_CORE` to 0 and change the pinmux to pins
that are available on your board.

How the routing was checked: in the *AM261x LaunchPad User's Guide*
(SPRUJF1D, section 2.12 "Pinmux Mapping", table "Pinmux Options for J1"),
`PR0_PRU1_GPIO19` is the mode 0 function of J1.3 and `PR0_PRU1_GPIO18` the mode
0 function of J1.4. SysConfig 1.26.2 resolves them to GPIO119 and GPIO120. The
SDK Ethernet pinmux for the LP (`icss_dual_emac/am261x-lp/pruicss_pinmux.h`)
does not use these two PRU GPIOs. This was a document and tool check only. It
was **not** checked against the LP schematic or on a board. In the standard
BoosterPack mux mode (BP_MUX_SW_S1:S0 = 00) J1.3 and J1.4 are the BoosterPack
UART3 RX and TX lines, so do not plug in a BoosterPack that drives them.

# Steps to run the example

Generic build, load and run steps are not repeated here, see the
[Getting Started](../../docs/getting_started.md) documents. The project
specific steps are:

1. **Wire the target.** The default target is the on-board CAT24M01 EEPROM
   on I2C0 of the AM261x-LP: connect J1.4 (SCL) to J1.9 (I2C0 SCL) and J1.3
   (SDA) to J1.10 (I2C0 SDA). I2C0 already has pull-ups on the board, so no
   resistors are needed. Do not use the SoC I2C0 at the same time.
   For an external target instead, connect it to J1.4 (SCL), J1.3 (SDA) and
   GND, power it from 3.3 V, and add a pull-up resistor on SCL and SDA (for
   example 2.2 k to 4.7 k to 3.3 V). The example also enables the internal
   pull-ups of both pads, but they are weak. Change `PRU_I2C_TARGET_ADDR`,
   `PRU_I2C_TARGET_REG`, `PRU_I2C_TARGET_REG_LEN` and `PRU_I2C_TEST_LEN` in
   `mcuplus/pru_i2c_example.c` for another device. The example writes 4 bytes
   at the target address, so do not point it at data you need.
2. **Build.** From the repository root (with `DEVICE`, `BUILD_MCUPLUS` and the
   tool paths set in `imports.mak`) run
   `make DEVICE=am261x BUILD_MCUPLUS=y`, or build only this project with
   `make -C examples/pru_i2c all DEVICE=am261x BUILD_MCUPLUS=y`. The PRU
   firmware is built first, the R5F build includes the generated
   `pru1_load_bin.h`. The R5F image is
   `mcuplus/am261x-lp/r5fss0-0_nortos/ti-arm-clang/pru_i2c.release.out`
   (the `.mcelf` boot image is generated next to it).

   **With CCS, the PRU firmware project and the R5F project must be in the
   same workspace.** The R5F project includes `pru1_load_bin.h` from
   `${WORKSPACE_LOC}/pru_i2c_am261x-lp_icss_m0_pru1_fw_ti-pru-cgt`, and the
   PRU project writes that header there in its post-build step. The
   checked-in copy in `firmware/am261x-lp/` is used by the makefile build
   only. So:
   1. Import `firmware/am261x-lp/icss_m0_pru1_fw/ti-pru-cgt` (and `pru0` if
      you run on PRU0) and `mcuplus/am261x-lp/r5fss0-0_nortos/ti-arm-clang`
      into one workspace. Keep the default project names, or update the
      `-I${WORKSPACE_LOC}/...` path of the R5F project.
   2. Build the PRU project, then the R5F project. CCS does not know the R5F
      project depends on the PRU project, so after a firmware change build
      the PRU project again before the R5F project.
3. **Run on the R5F core** (r5fss0-0) and open the UART0 console (the log
   output of the example goes to UART0, like in the other AM261x examples).

## Expected output

With a responding target:

```
PRU I2C master example started
PRU core 1, SCL = PR0_PRU1_GPIO18, SDA = PR0_PRU1_GPIO19, target 0x50
Write 4 bytes at pointer 0x0400: response 0x0500 (COMMAND_SUCCESS)
Write pointer 0x0400: response 0x0500 (COMMAND_SUCCESS)
Read 4 bytes: response 0x0500 (COMMAND_SUCCESS)
  byte 0: wrote 0xA5, read 0xA5
  byte 1: wrote 0xB4, read 0xB4
  byte 2: wrote 0x87, read 0x87
  byte 3: wrote 0x96, read 0x96
PASS: PRU I2C write/read back
All tests have passed!!
```

With no target on the bus the first transfer fails with
`response 0x0508 (ADDRESS_ACKNOWLDEGE_FAILED (no ACK from target))` and the
example prints `Some tests have failed!!`.
A `TIME_OUT_ERROR (no response from PRU)` means the PRU did not answer within
100 ms, for example because the firmware is not running or the setup command
was not accepted.

# Known limitations

* Master mode only, one instance (instance 0) per PRU core, no multi-master
  arbitration, 7-bit addressing in the example (the `CON` bit for 10-bit
  addressing exists in the firmware interface but is not used here; SMBus is
  7-bit only).
* The demo uses plain I2C writes and reads; the SMBus commands are described
  above but not exercised by the example code.
* The START and STOP bits of `CON` are latched by the setup command. The
  example sets both, so each transfer is a complete START ... STOP transaction.
  The pointer-then-read sequence of the demo therefore uses two separate
  transactions and works only with targets that keep their pointer across a
  STOP (EEPROM-like). Targets that need a repeated START are not covered.
* **Bus frequency.** The `IEP_CMP_INCREMENT_VAL_*` constants in
  `pru_i2c_interface.h` assume a 200 MHz IEP clock. With the default SysConfig
  settings of this example the IEP clock is 250 MHz
  (`CONFIG_PRU_ICSS0_IEP_CLK_FREQ_HZ` in the generated `ti_drivers_config.h`;
  200 MHz needs the R5F at 400 MHz), so the example derives the increment from
  that define instead (`PRU_I2C_IEP_INCREMENT`). The tick is the larger of
  1/(4 x `PRU_I2C_BUS_HZ`) and 0.68 us, so that SCL low meets the Fast-mode
  minimum of 1.3 us. At 250 MHz and 400 kHz that is 170 IEP clocks per tick,
  about 368 kHz before the SCL rise time is added. The same floor gave 367.6 kHz on an LP-AM263 (200 MHz IEP
  clock), computed from the IEP settings, not measured with a scope.
* The example polls the IRQ flag instead of using the PRU interrupt.
* The example is built for NORTOS on the r5fss0-0 core of the AM261x-LP only.
* On the AM261x-LP, clock stretching was not tested (the EEPROM does not stretch).

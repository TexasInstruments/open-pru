# GPIO Toggle

## Introduction

This example acts as a basic demonstration of toggling PRU GPO signals high and low.

## Overview 

This example demonstrates a PRU core driving PRU GPO signals directly by writing to register R30. The PRU toggles bit 4 of R30, which drives PRU GPO4, to generate a digital oscillating signal, showcasing the basic PRU GPO control capabilities of the PRU subsystem.

The PRU firmware is written in assembly (`firmware/main.asm`). The same example written in C is in `gpio_toggle_c`. The R5F core (running FreeRTOS) loads the PRU firmware onto the PRU cores. On AM64x, AM243x and AM263Px, the R5F also configures the board's I/O expander over I2C so that the PRU signals reach the board pins. Without this step the pin stays silent.

On PocketBeagle 2 (AM62x) there is no R5F host. Linux running on the A53 loads the PRU firmware through remoteproc, and a device tree overlay in this project routes the pins to the board headers. See [Steps to Run on PocketBeagle 2 (AM62x)](#steps-to-run-on-pocketbeagle-2-am62x).

The implementation varies slightly depending on the target device:
- For PocketBeagle 2: The example toggles PRU0 GPO4 and PRU1 GPO4
- For AM261x: The example toggles PRU1 GPO4
- For AM263x and AM263Px: The example toggles PRU0 GPO4
- For AM64x and AM243x: The example toggles PRU0 GPO4 and PRU1 GPO4

For AM261-LP, the toggled signal is routed to a readily accessible location on the development boards - Pin 5 of the Boosterpack header J1/J3 on the launchpad and for AM261-SOM EVM, to the Pin 93 of J3 header (in J3 Row B). For AM263x and AM263Px, the toggled signal is routed to Pin 17 of the Boosterpack header J2 on the respective LaunchPads. This makes it convenient for users to observe and measure the output using standard measurement equipment like oscilloscopes or logic analyzers.

For AM64x and AM243x, to verify the GPO pin toggle, the user will require a J2 High Speed Expansion Connector (TMDS64DC01 used) to get the required pin outs and measure the output using standard measurement equipment like oscilloscopes or logic analyzers.

Cores Tested for AM64x and AM243x: PRU0 and PRU1.
The default pinmux enables GPO4 on both PRU cores for AM64x and AM243x, and the R5F loads the same firmware on PRU0 and PRU1, so both toggle independently:
- PRU0 GPO4: Pin A13 of the EVM J2 header. On the TMDS64DC01 high speed expansion board, this is Pin 9 of J2.
- PRU1 GPO4: Pin B13 of the EVM J2 header. On the TMDS64DC01 high speed expansion board, this is Pin 13 of J4.

For PocketBeagle 2, the toggled signals are routed to the board expansion headers. To verify the GPO pin toggle, probe the header pins with standard measurement equipment like oscilloscopes or logic analyzers. All signals on the headers are 3.3 V.

Cores Tested for PocketBeagle 2: PRU0 and PRU1.
The device tree overlay `linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtso` muxes both pads as PRU GPO4, so both cores toggle independently:
- PRU0 GPO4: Pin P1.31 of the PocketBeagle 2 header (pad Y22, pinmux mode 5, `PR0_PRU0_GPO4`).
- PRU1 GPO4: Pin P2.10 of the PocketBeagle 2 header (pad AD21, pinmux mode 3, `PR0_PRU1_GPO4`).

Pin details: https://docs.beagleboard.org/boards/pocketbeagle-2/04-expansion.html

The oscillating signal generated can be used to validate proper PRU operation and PRU GPO pinmux configuration, making this example particularly useful for initial hardware bring-up and verification of PRU GPO functionality.

## Supported Combinations

Refer to open-pru/academy/readme.md > Supported processors per-project
for the list of processors that support building this project, and information
about porting this project to other processors.

## Expected output

On PocketBeagle 2, with the PRU clock measured at 250 MHz, the pin stays high
for about 0.8 ms and low for about 0.8 ms: a 625 Hz square wave with a duty
cycle of about 50%. The cycle count calculation is in the comment above
`main_loop` in `firmware/main.asm`.

On other boards the frequency changes in proportion to the PRU clock.

The PRU core clock depends on the device and on how the host software
configures it. Different devices support different PRU core frequencies.
The [PRU Subsystem Features Comparison](https://www.ti.com/lit/sprac90)
app note lists the maximum frequency per device. Check the device datasheet
and TRM, and the clock settings for the frequencies you can use.

For how many cycles each PRU instruction takes, and how to measure the
cycle count on hardware or in the simulator, see the
[PRU timing reference](https://github.com/TexasInstruments/pru-simulator/blob/main/skills/pru-assembly/references/timing.md)
in the pru-simulator repository.

## Validated HW & SW

This project was tested on hardware with these software versions:

| Processor | Hardware | Software                                |
| --------- | -------- | --------------------------------------- |
| am261x    | FIXME     | MCU PLUS SDK FIXME, OpenPRU FIXME         |
| am263px   | FIXME     | MCU PLUS SDK FIXME, OpenPRU FIXME         |
| am263x    | FIXME     | MCU PLUS SDK FIXME, OpenPRU FIXME         |
| am62x     | PocketBeagle 2  | Linux Debian 13 v7.3.x-k3 IoT 2026-11-24, OpenPRU v2026.02.00   |
| am64x     | TMDS64EVM PROC101D, E2  | MCU PLUS SDK 12.01.00.33, OpenPRU v2026.02.00   |
| am243x    | TMDS243EVM PROC101D, E2  | MCU PLUS SDK 12.00.00.26, OpenPRU v2026.02.00   |

## Steps to Run the Example

1. Build and run the PRU firmware. For PocketBeagle 2, follow [Steps to Run on PocketBeagle 2 (AM62x)](#steps-to-run-on-pocketbeagle-2-am62x)
2. Connect a logic analyzer or oscilloscope to header pin for your board (see Overview) to observe the toggling signal

## Steps to Run on PocketBeagle 2 (AM62x)

On AM62x, Linux loads the PRU cores through remoteproc.
Background: [AM62x PRU Initialization for Linux](https://dev.ti.com/tirex/explore/node?isTheia=false&node=A__ATA02DgmSmO-anrdi-OwKA__AM62-ACADEMY__uiYMDcq__LATEST)

1. On your PC (needs `make`, the PRU compiler, `cpp` and `dtc`), build the
   firmware with `make DEVICE=am62x`, then build the overlay. `<dts-dir>` is
   the directory that contains `k3-pinctrl.h`, from the device tree sources
   of your board's kernel:
   ```
   cpp -nostdinc -undef -x assembler-with-cpp -I <dts-dir> \
       linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtso \
     | dtc -@ -I dts -O dtb -o linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtbo -
   ```
2. Copy the files to the board. `<user>` is the login name in the board's login banner:
   ```
   scp firmware/am62x-pocketbeagle2/pruss0_pru0_fw/ti-pru-cgt/generated/gpio_toggle_am62x-pocketbeagle2_pruss0_pru0_fw.out \
       firmware/am62x-pocketbeagle2/pruss0_pru1_fw/ti-pru-cgt/generated/gpio_toggle_am62x-pocketbeagle2_pruss0_pru1_fw.out \
       linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtbo \
       <user>@<board>:~/
   ```
   If the board is reachable only over USB, first give the board and your PC
   IP addresses in the same subnet, and use the board's address as `<board>`.
3. On the board, move the files to the correct locations (root needed):
   ```
   sudo cp ~/gpio_toggle_am62x-pocketbeagle2_pruss0_pru0_fw.out \
       ~/gpio_toggle_am62x-pocketbeagle2_pruss0_pru1_fw.out /lib/firmware/
   sudo cp ~/k3-am62-pocketbeagle2-gpio-toggle.dtbo /boot/firmware/overlays/
   ```
   On BeagleBoard, use `sudo` to edit `/boot/firmware/extlinux/extlinux.conf`. In
   the default entry, add the overlay to the `fdtoverlays` line and keep the
   overlays already listed, separated by spaces:
   ```
   fdtoverlays /overlays/k3-am62-pocketbeagle2-gpio-toggle.dtbo
   ```
   Do not load it together with another overlay that uses the same pins or
   PRU cores. Then run `sudo reboot`. Other images load overlays differently.
4. After the reboot, start the cores. Match each core by its name, since the
   `remoteproc` number can change:
   ```
   for r in /sys/class/remoteproc/remoteproc*; do echo "$r $(cat $r/name) $(cat $r/firmware)"; done
   echo start | sudo tee /sys/class/remoteproc/remoteproc<N>/state   # N: 30074000.pru (PRU0)
   echo start | sudo tee /sys/class/remoteproc/remoteproc<M>/state   # M: 30078000.pru (PRU1)
   ```
   Each firmware name must be `gpio_toggle_am62x-pocketbeagle2_pruss0_pru<n>_fw.out`.
   Otherwise the overlay did not apply. To stop a core, run the same command with `stop`.

## Debug steps

If the pin does not toggle, work through steps 1-4. Steps 5 and 6 are
firmware edits to try once the basic example works.

Steps 1-3 are for MCU+ targets (R5F host, CCS). On AM62x, do these checks
instead of steps 1-3, then step 4:

- Core state: `/sys/class/remoteproc/remoteproc<N>/state` must read `running`.
  If `start` fails, run `sudo dmesg | tail` and look for firmware load errors.
- Overlay: each core's `firmware` file must name this example's `.out`
  (see the PocketBeagle 2 steps above). If not, check the `fdtoverlays` line and reboot.
- Pin routing: run `sudo devmem2 0xF40F0` (P1.31) or `sudo devmem2 0xF4174`
  (P2.10). The low 4 bits must equal the pinmux mode in the Overview. Mode 7
  means the pad is still at its default, so the overlay did not apply.

1. **Is the R5F application running?** Open the UART console. The host
   application asserts on most initialization failures (`Board_driversOpen()`, I/O expander, `PRUICSS_initMemory()`, `PRUICSS_loadFirmware()`). If it halts with an assert, the PRU is never
   started. `Drivers_open()` and `PRUICSS_open()` return values are not
   checked in this example.
2. **Is the PRU running?** In CCS, connect to the PRU core (for example
   PRU_ICSSG0_PRU0) and halt it. The program counter should be inside
   `main_loop`. Set a breakpoint on each `ldi r30.b0` line, resume, and check
   R30 in the Registers view each time a breakpoint hits: it should alternate
   between `0x10` and `0x00`. If R30 changes but the pin does not toggle,
   the PRU is running and the problem is the pin routing (step 3).
3. **Is the pin routed to the header?** On AM64x, AM243x and AM263Px the
   I/O expander must be set (done in `gpio_toggle.c`). Also check that GPO4
   is enabled for the right PRU core in `example.syscfg`.
4. **Are you probing the right header pin?** PRU0 GPO4 and PRU1 GPO4 are
   different pins. See the Overview for which header pin belongs to which core.
5. **Slow it down.** Set `DELAY_COUNT` in `main.asm` to `50000000`, which
   gives a half period of about 0.4 s at 250 MHz (PocketBeagle 2). You can now see the
   signal change on a multimeter or on an LED.
6. **Toggle all pins at once.** In `main.asm` change the R30 writes to
   `ldi32 r30, 0xFFFFFFFF` and `ldi32 r30, 0x00000000`. Pins only show a
   signal if they are pinmuxed as PRU GPOs in `example.syscfg`.

# GPIO Toggle

## Introduction

This example acts as a basic demonstration of toggling PRU GPO signals high and low.

## Overview 

This example demonstrates a PRU core driving PRU GPO signals directly by writing to register R30. The PRU toggles bit 4 of R30, which drives PRU GPO4, to generate a digital oscillating signal, showcasing the basic PRU GPO control capabilities of the PRU subsystem.

The PRU firmware is written in assembly (`firmware/main.asm`). The same example written in C is in `gpio_toggle_c`. The R5F core (running FreeRTOS) loads the PRU firmware onto the PRU cores. On AM64x, AM243x and AM263Px, the R5F also configures the board's I/O expander over I2C so that the PRU signals reach the board pins. Without this step the pin stays silent.

On AM62x (PocketBeagle 2) there is no R5F host. Linux running on the A53 loads the PRU firmware through remoteproc, and a device tree overlay in this project routes the pins to the board headers. See [Steps to Run on PocketBeagle 2 (AM62x)](#steps-to-run-on-pocketbeagle-2-am62x).

The implementation varies slightly depending on the target device:
- For AM62x (PocketBeagle 2): The example toggles PRU0 GPO4 and PRU1 GPO4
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

With the default `DELAY_COUNT = 100000`, one full cycle takes 400007 PRU
cycles with a duty cycle of about 50%, so the output frequency is
(PRU clock) / 400007. For example, a 200 MHz PRU clock gives a ~500 Hz square
wave and a 250 MHz clock gives ~625 Hz. The cycle count calculation is in the
comment above `main_loop` in `firmware/main.asm`.

This is a calculated value. If your scope shows a different frequency, check
the PRU clock first.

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
| am62x     | PocketBeagle 2  | BeagleBoard.org Debian Trixie IoT Image 2026-11-24, kernel 7.3.5-arm64-k3-r13, OpenPRU v2026.02.00   |
| am64x     | TMDS64EVM PROC101D, E2  | MCU PLUS SDK 12.01.00.33, OpenPRU v2026.02.00   |
| am243x    | TMDS243EVM PROC101D, E2  | MCU PLUS SDK 12.00.00.26, OpenPRU v2026.02.00   |

## Steps to Run the Example

1. Build and run the PRU firmware. For PocketBeagle 2, follow [Steps to Run on PocketBeagle 2 (AM62x)](#steps-to-run-on-pocketbeagle-2-am62x)
2. Connect a logic analyzer or oscilloscope to header pin for your board (see Overview) to observe the toggling signal

## Steps to Run on PocketBeagle 2 (AM62x)

On AM62x, Linux loads the PRU cores through remoteproc.
Background: [AM62x PRU Initialization for Linux](https://dev.ti.com/tirex/explore/node?isTheia=false&node=A__ATA02DgmSmO-anrdi-OwKA__AM62-ACADEMY__uiYMDcq__LATEST)

1. On your PC, build the firmware (needs `make` and the PRU compiler):
   ```
   make DEVICE=am62x
   ```
2. Find the directory that contains `k3-pinctrl.h` in the device tree sources
   of your board's kernel. The next step calls this directory `<dts-dir>`.
3. Build the overlay (needs `cpp` and `dtc`). The overlay uses the kernel's
   pinmux macros (`AM62X_IOPAD()`, `PIN_OUTPUT`). `dtc` has no preprocessor,
   so it cannot expand them. The Linux kernel build runs `cpp` before `dtc`
   for the same reason. Because this overlay is built outside the kernel
   tree, run `cpp` yourself and pipe its output into `dtc`:
   ```
   cpp -nostdinc -undef -x assembler-with-cpp -I <dts-dir> \
       linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtso \
     | dtc -@ -I dts -O dtb -o linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtbo -
   ```
   If you add the `.dtso` to a Linux kernel tree instead, add the matching
   `.dtbo` to the device tree Makefile in that directory
   (`arch/arm64/boot/dts/ti/Makefile`). Then `make dtbs` runs `cpp` and `dtc`
   internally, so this manual command is not needed.
4. Copy the files to the board. `<user>` is the login name in the board's login banner:
   ```
   scp firmware/am62x-pocketbeagle2/pruss0_pru0_fw/ti-pru-cgt/generated/gpio_toggle_am62x-pocketbeagle2_pruss0_pru0_fw.out \
       firmware/am62x-pocketbeagle2/pruss0_pru1_fw/ti-pru-cgt/generated/gpio_toggle_am62x-pocketbeagle2_pruss0_pru1_fw.out \
       linux/am62x-pocketbeagle2/k3-am62-pocketbeagle2-gpio-toggle.dtbo \
       <user>@<board>:~/
   ```
   If the board is reachable only over USB, first give the board and your PC
   IP addresses in the same subnet, and use the board's address as `<board>`.
5. On the board, copy the firmware files to `/lib/firmware`. Root is needed.
   On the TI default Linux image you are already logged in as root, so leave
   out `sudo`:
   ```
   sudo cp ~/gpio_toggle_am62x-pocketbeagle2_pruss0_pru0_fw.out \
       ~/gpio_toggle_am62x-pocketbeagle2_pruss0_pru1_fw.out /lib/firmware/
   ```
6. On the board, copy the overlay file. The location depends on the image:
   - BeagleBoard:
     ```
     sudo cp ~/k3-am62-pocketbeagle2-gpio-toggle.dtbo /boot/firmware/overlays/
     ```
   - TI Linux SDK:
     ```
     cp ~/k3-am62-pocketbeagle2-gpio-toggle.dtbo /boot/dtb/ti/
     ```
7. Enable the overlay. The file to edit depends on the image:
   - BeagleBoard: use `sudo` to edit `/boot/firmware/extlinux/extlinux.conf`.
     In the default entry, add the overlay to the `fdtoverlays` line and keep
     the overlays already listed, separated by spaces:
     ```
     fdtoverlays /overlays/k3-am62-pocketbeagle2-gpio-toggle.dtbo
     ```
   - TI Linux SDK: edit `uEnv.txt` in the boot partition of the SD card. Add
     the overlay to the `name_overlays` line and keep the overlays already
     listed, separated by spaces:
     ```
     name_overlays=ti/k3-am62-pocketbeagle2-gpio-toggle.dtbo
     ```
     See [How to enable DT overlays in linux](https://software-dl.ti.com/processor-sdk-linux/esd/AM62X/latest/exports/docs/linux/How_to_Guides/Target/How_to_enable_DT_overlays_in_linux.html).
   - Other images load overlays differently. Check the documentation for
     your image.

   Do not load it together with another overlay that uses the same pins or
   PRU cores.
8. Reboot the board (`sudo reboot` on BeagleBoard, `reboot` as root).
9. After the reboot, list the remoteproc devices on the board:
   ```
   for r in /sys/class/remoteproc/remoteproc*; do echo "$r $(cat $r/name) $(cat $r/firmware)"; done
   ```
   Each line shows the device path, the core name, and the firmware name.
   For example (your `remoteproc` numbers can differ):
   ```
   /sys/class/remoteproc/remoteproc0 5000000.m4fss rproc-m4fss-fw
   /sys/class/remoteproc/remoteproc1 30074000.pru gpio_toggle_am62x-pocketbeagle2_pruss0_pru0_fw.out
   /sys/class/remoteproc/remoteproc2 30078000.pru gpio_toggle_am62x-pocketbeagle2_pruss0_pru1_fw.out
   ```
   The core name `30074000.pru` is PRU0 and `30078000.pru` is PRU1.
10. Check the firmware name of each PRU core, in the listing above or in
    `/sys/class/remoteproc/remoteproc<N>/firmware`. If the firmware name is
    not `gpio_toggle_am62x-pocketbeagle2_pruss0_pru<n>_fw.out` (`<n>` is the PRU
    number), the overlay did not apply.
11. Start PRU0. Replace `<N>` with the `remoteproc` number on the
    `30074000.pru` line (`1` in the example above):
    - BeagleBoard:
      ```
      echo start | sudo tee /sys/class/remoteproc/remoteproc<N>/state
      ```
    - TI Linux SDK (logged in as root):
      ```
      echo start > /sys/class/remoteproc/remoteproc<N>/state
      ```
12. Start PRU1. Replace `<M>` with the `remoteproc` number on the
    `30078000.pru` line (`2` in the example above):
    - BeagleBoard:
      ```
      echo start | sudo tee /sys/class/remoteproc/remoteproc<M>/state
      ```
    - TI Linux SDK (logged in as root):
      ```
      echo start > /sys/class/remoteproc/remoteproc<M>/state
      ```

To stop a core, run the same command with `stop` instead of `start`.

## Changing the PRU clock from Linux (optional)

On AM62x, `k3-am62-main.dtsi` sets the PRU core clock to the 250 MHz
interface clock (ICLK) by default, which minimizes PRU read/write latency to
locations outside the PRU subsystem. To run the PRU at another frequency, such
as 200 MHz or 333 MHz, the device tree must select `core_clk` as the parent of
the PRU core clock mux (`pruss_coreclk_mux`) and set the rate of its source
clock. See
[FAQ: PRU_ICSSG: How to check and set PRU core frequency in Linux](https://e2e.ti.com/support/processors-group/processors/f/processors-forum/1049800/faq-pru_icssg-how-to-check-and-set-pru-core-frequency-in-linux)
for the steps and for how to check the resulting clock. The FAQ is written for
AM64x, so use the AM62x clock IDs from the TISCI documentation.

## Debug steps

If the pin does not toggle, work through steps 1-4. Steps 5 and 6 are
firmware edits to try once the basic example works.

Steps 1-3 are for MCU+ targets (R5F host, CCS). On Linux targets, do these checks
instead of steps 1-3, then step 4:

- Core state: `/sys/class/remoteproc/remoteproc<N>/state` must read `running`.
  If `start` fails, run `sudo dmesg | grep -E "remoteproc|rproc|pru"` and look
  for firmware load errors. The log should also show remoteproc finding the
  PRU cores at boot.
- Overlay: check the firmware names as in step 10 of the PocketBeagle 2 steps.
  If they are wrong, check that the overlay is enabled (step 7) and reboot.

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
   gives a half period of 100,000,000 / (PRU clock) seconds, for example 0.5 s
   at 200 MHz. You can now see the signal change on a multimeter or on an LED.
6. **Toggle all pins at once.** In `main.asm` change the R30 writes to
   `ldi32 r30, 0xFFFFFFFF` and `ldi32 r30, 0x00000000`. Pins only show a
   signal if they are pinmuxed as PRU GPOs in `example.syscfg`.

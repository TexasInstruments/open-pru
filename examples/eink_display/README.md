# E-ink Display

[Overview](#overview)  
[Supported Combinations](#supported-combinations)  
[Validated HW & SW](#validated-hw--sw)  
[Hardware setup](#hardware-setup)  
[Steps to run the example](#steps-to-run-the-example)  
[How it works](#how-it-works)  
[Tests](#tests)

## Overview

Shows images from a PC on a Waveshare 7.3inch e-Paper HAT (E), 800 x 480 pixels
in six colours:

* ICSSG0 PRU0 is the SPI driver of the panel. It also does the power
  sequence, the refresh and the time-outs.
* ICSSG1 PRU1 and PRU0 receive images and send replies over Gigabit Ethernet
  (UDP), without an Ethernet stack on the R5F.
* The R5F starts the PRUs, checks each image and keeps the minimum time
  between two refreshes.
* A PC program (Rust, window and command line) converts any image to the six
  colours and sends it.

## Supported Combinations

See "Supported processors per-project" in
[examples/readme.md](../readme.md#supported-processors-per-project).

## Validated HW & SW

Hardware:

* LP-AM243 LaunchPad, pins taken from the Rev A schematic (PROC109A)
  <!-- FIXME: add the revision printed on the board that was tested -->
* Waveshare 7.3inch e-Paper HAT (E)
* Linux PC with a Gigabit Ethernet port

Software:

* MCU+ SDK AM243x 12.01.00.33
* CCS 21.0.1, SysConfig 1.28.1
* PRU CGT 2.3.3, TI Arm Clang 5.1.1
* OpenPRU `main` at commit e05ee74a
* Rust 1.99.1 (PC program)

## Hardware setup

Set the switch on the HAT to 4-line SPI (BS = 0). Wire it while the board has
no power, with wires up to 20 cm. BP is the BoosterPack pin number printed on
the LaunchPad.

| HAT | LaunchPad | PRU0 |
|---|---|---|
| VCC | BP.1 (3.3 V, never the 5 V on BP.21 next to it) | |
| GND | BP.20 | |
| DIN | BP.15 | GPO13 |
| CLK | BP.7 | GPO16 |
| CS | BP.18 | GPO17 |
| DC | BP.19 | GPO3 |
| RST | BP.13 | GPO5, also switches the supply of the panel |
| BUSY | BP.12 | GPI15, low = busy |

> [!WARNING]
> BUSY has the supply voltage of the HAT. 5 V on VCC can damage the AM243x.

Connect the PC to **J18** with an Ethernet cable. The port of the PC needs an
IPv4 address with a mask of /24 or shorter, for example 192.168.1.10/24. The
board needs no address. A firewall on the PC must let UDP from port 5005 in.

## Steps to run the example

1. Build this project and load `eink_display.release.out` on R5FSS0-0. The
   R5F loads all three PRU programs. The console (UART0, 115200 baud) then
   shows:

   ```
   [NET] link 1000 Mbit/s full duplex after 3620 ms
   [EPD] PASS: ready for images
   ```

   The PC program of step 2 can load it too, without opening CCS: `eink load`
   or the button **Load program**. It uses the scripting tool of CCS
   (`CCS_PATH`, default `~/ti/ccs2101/ccs`) and the USB port of the LaunchPad.
   `python3 tools/run_board.py <path to the .out file>` does the same and
   prints the console.

   The program is in RAM. Load it again after each power-off. The panel keeps
   its picture without power.

2. Build the PC program:

   ```
   $ cd pc_app
   $ cargo build --release
   ```

3. Start `target/release/eink`, open or drop an image and press **Send**. Or
   use the command line:

   ```
   $ eink send photo.jpg --wait    # options: --scale fill, --rotate 90, --now
   $ eink load                     # load the program over USB
   $ eink status                   # what the display is doing
   $ eink now                      # show the waiting image at once
   $ eink preview photo.jpg out.png
   ```

4. Expected result: the image appears after a refresh of about 26 s, and the
   console shows `[EPD] PASS: image shown, refresh 26192 ms`.

Waveshare asks for at least 180 s between two refreshes. An image that comes
earlier waits, and a newer one replaces it. The 180 s also count from the
start of the board. `--now` and "Show now" skip the wait. Waveshare also asks
for a refresh at least every 24 hours; this example does not do that by itself.

## How it works

The PC sends an image in 150 UDP packets. ICSSG1 PRU1 writes them straight into
MSRAM (two buffers of 192000 bytes from 0x70100000; two pixels per byte, the
left pixel in the high nibble). The R5F asks for missing packets again, checks
a CRC-32 over the image and passes its address to ICSSG0 PRU0. That core
switches the panel on, sends the start-up registers and the image at 5.1 MHz,
refreshes the panel and switches it off again. If BUSY hangs, it switches the
supply of the panel off and reports an error.

Packet layout, buffers and rules are in [docs/design.md](docs/design.md). Cycle
budgets and register maps are at the top of each `main.asm`.

Measured on the board: 7.5 ms per upload, 2700 uploads without a lost packet.

> [!NOTE]
> The RX_L2 FIFO must be reset once, directly after the end of a frame. A
> second reset after some more work hits the start of the next frame at full
> line rate; it cost up to 6 % of all frames in this project.

| File | Content |
|---|---|
| `firmware/am243x-lp/icss_g0_pru0_fw/main.asm` | display driver |
| `firmware/am243x-lp/icss_g1_pru1_fw/main.asm` | Ethernet receiver |
| `firmware/am243x-lp/icss_g1_pru0_fw/main.asm` | Ethernet sender |
| `firmware/*_shared.inc`, `mcuplus/*_shared.h` | mailboxes, packet layout |
| `mcuplus/eink_main.c` | R5F program |
| `mcuplus/upload.c` | upload logic and 180 s rule, also compiled for the tests |
| `mcuplus/eth_init.c` | Ethernet port and PHY set-up |
| `pc_app/` | PC program |
| `tests/`, `tools/` | tests on the PC, loading without CCS, test pattern |

The command sequence of the panel is the one of Waveshare's `EPD_7in3e.c`
(github.com/waveshareteam/e-Paper), the timing limits are from the user manual
of the panel. The Ethernet set-up and the receive loop come from the
electronica 2026 example `pdm_audio_eth`.

## Tests

`make -C tests` runs all tests on the PC in about a minute (Linux, 15
processes). Nothing touches the board. They need Rust, a C compiler, Python with
pytest and Pillow, and the pru-simulator (`PRU_SIM_DIR`, default
`~/GitHub/pru-simulator`):

* the three PRU programs in the simulator, against models of the panel (with
  the timing limits of its data sheet) and of the Ethernet FIFOs
* the PC program against the real `upload.c` behind a network that loses,
  repeats and damages packets

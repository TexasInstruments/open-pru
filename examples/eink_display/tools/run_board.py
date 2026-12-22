#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""Load the program over USB and show its console: run_board.py PROGRAM.out

The panel is not refreshed until an image is sent."""
import glob
import os
import pathlib
import select
import subprocess
import sys
import termios
import time

HERE = pathlib.Path(__file__).resolve().parent
CCS = pathlib.Path(os.environ.get("CCS_PATH",
                                  pathlib.Path.home() / "ti/ccs2101/ccs"))
TIMEOUT_S = 120
BANNER = "[EPD] e-paper display"      # first line of the program


def open_console():
    ports = sorted(glob.glob("/dev/serial/by-id/*XDS110*if00"))
    if not ports:
        sys.exit("no LaunchPad found on USB")
    fd = os.open(ports[0], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attr = termios.tcgetattr(fd)
    attr[0] = attr[1] = attr[3] = 0                     # raw
    attr[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    attr[4] = attr[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attr)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def main():
    program = pathlib.Path(sys.argv[1]).resolve(strict=True)
    console = open_console()
    loader = subprocess.Popen(
        [str(CCS / "scripting/run.sh"), str(HERE / "load.js"),
         str(HERE / "AM2434_ALX.ccxml"), str(program)])
    text, end = "", time.monotonic() + TIMEOUT_S
    # Only text after the banner counts: the debugger may still hold console
    # output of the program that ran before.
    while "[EPD] END" not in text.rpartition(BANNER)[2] or BANNER not in text:
        if time.monotonic() > end:
            sys.exit("time-out: the program did not finish")
        if loader.poll() not in (None, 0):
            sys.exit("loading failed")
        if select.select([console], [], [], 0.5)[0]:
            new = os.read(console, 4096).decode("ascii", "replace")
            text += new
            print(new.replace("\r", ""), end="", flush=True)
    loader.wait(30)
    return 0 if "[EPD] PASS" in text.rpartition(BANNER)[2] else 1


if __name__ == "__main__":
    sys.exit(main())

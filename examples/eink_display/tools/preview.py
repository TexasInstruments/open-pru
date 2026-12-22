#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""Draw the firmware's test pattern on the PC: preview.py OUT.png

Compiles tests/test_pattern.c."""
import ctypes
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WIDTH, HEIGHT = 800, 480
# colour codes of the panel as RGB; code 4 does not exist
PALETTE = {0: (0, 0, 0), 1: (255, 255, 255), 2: (255, 230, 0),
           3: (200, 0, 0), 5: (0, 60, 200), 6: (0, 140, 60)}


def draw() -> bytes:
    """The frame as sent to the panel, 192000 bytes."""
    # one library per process: the tests run in parallel
    lib = ROOT / "build" / f"test_pattern_{os.getpid()}.so"
    lib.parent.mkdir(exist_ok=True)
    subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", "-O2", "-shared",
                    "-fPIC", "-o", str(lib),
                    str(ROOT / "tests" / "test_pattern.c")], check=True)
    frame = ctypes.create_string_buffer(WIDTH * HEIGHT // 2)
    ctypes.CDLL(str(lib)).test_pattern_draw(frame)
    lib.unlink()
    return frame.raw


def to_image(frame: bytes):
    from PIL import Image
    pixels = [PALETTE[code] for byte in frame
              for code in (byte >> 4, byte & 15)]
    image = Image.new("RGB", (WIDTH, HEIGHT))
    image.putdata(pixels)
    return image


if __name__ == "__main__":
    out = pathlib.Path(sys.argv[1])
    out.parent.mkdir(parents=True, exist_ok=True)
    to_image(draw()).save(out)
    print(out)

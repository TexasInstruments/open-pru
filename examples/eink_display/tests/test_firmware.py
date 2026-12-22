# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""Runs the clpru-built PRU0 firmware against the panel model, checks the
test pattern and that the shared definitions agree."""
import os
import pathlib
import random
import re
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parent.parent
SIM = pathlib.Path(os.environ.get(
    "PRU_SIM_DIR", pathlib.Path.home() / "GitHub/pru-simulator"))
sys.path[:0] = [str(SIM), str(ROOT / "tests"), str(ROOT / "tools")]

import preview                                              # noqa: E402
from panel_model import CS, DC, DIN, CLK, RST, Panel        # noqa: E402
from simulator import Simulator                             # noqa: E402

SHM, FRAME = 0x10000, 0x70100000
MS_LOOPS = 2                        # 1 "ms" in the simulator
MS = 2 * MS_LOOPS + 11              # cycles of one FN_WAIT_IDLE step
INIT = [
    (0xAA, [0x49, 0x55, 0x20, 0x08, 0x09, 0x18]), (0x01, [0x3F]),
    (0x00, [0x5F, 0x69]), (0x03, [0x00, 0x54, 0x00, 0x44]),
    (0x05, [0x40, 0x1F, 0x1F, 0x2C]), (0x06, [0x6F, 0x1F, 0x17, 0x49]),
    (0x08, [0x6F, 0x1F, 0x1F, 0x22]), (0x30, [0x03]), (0x50, [0x3F]),
    (0x60, [0x02, 0x00]), (0x61, [0x03, 0x20, 0x01, 0xE0]), (0x84, [0x01]),
    (0xE3, [0x2F]), (0x04, []),
]
FINISH = [(0x04, []), (0x06, [0x6F, 0x1F, 0x17, 0x49]), (0x12, [0x00]),
          (0x02, [0x00]), (0x07, [0xA5])]
BUSY = {0x04: 40 * MS, 0x12: 1500 * MS, 0x02: 30 * MS}


def defines(path, pattern):
    return {name: int(value, 0) for name, value
            in re.findall(pattern, path.read_text(), re.M)}


ASM = defines(ROOT / "firmware/epd_shared.inc",
              r"^(EPD_\w+)\s+\.set\s+(\w+)")


def build(name, **symbols):
    out = ROOT / "build" / name
    flags = " ".join(f"--asm_define={k}={v}" for k, v in symbols.items())
    subprocess.run(
        ["make", "-B", "-C",
         str(ROOT / "firmware/am243x-lp/icss_g0_pru0_fw/ti-pru-cgt"),
         f"GEN_DIR={out}", f"MCU_HEX_PATH={out}/load.h",
         f"PRU_ASM_DEFINES={flags}",],
        check=True, capture_output=True)
    return (out / "eink_display_am243x-lp_icss_g0_pru0_fw.out").read_bytes()


@pytest.fixture(scope="session")
def firmware():
    """real SPI timing, short delays"""
    return build("sim", MS_LOOPS=MS_LOOPS)


class Rig:
    def __init__(self, elf, busy=BUSY, **kwargs):
        self.sim = Simulator(str(SIM / "config/memory_am243x.cfg"))
        assert self.sim.load_elf("pru0", elf) == []
        pins = 1 << DC | 1 << RST | 1 << DIN | 1 << CLK | 1 << CS
        self.sim.set_gpio_drive_mask("pru0", pins)
        self.panel = self.sim.attach_device("pru0", Panel(busy, **kwargs))
        self.sim.step("pru0", 200)
        assert self.get("EPD_MAGIC") == ASM["EPD_MAGIC_VALUE"]

    def get(self, name):
        return int.from_bytes(
            self.sim.memory_read(SHM + ASM[name], 4), "little")

    def put(self, name, value):
        self.sim.memory.write(SHM + ASM[name], value.to_bytes(4, "little"))

    def run(self, frame, command=1, max_steps=3_000_000):
        if frame:
            self.sim.memory.write(FRAME, frame)
        done = self.get("EPD_DONE_COUNT")
        self.put("EPD_FRAME_ADDR", FRAME)
        self.put("EPD_FRAME_LEN", len(frame))
        self.put("EPD_CMD", command)
        for _ in range(0, max_steps, 1000):
            state = self.sim.step("pru0", 1000)
            assert state["fault"] is None and not state["halted"]
            if self.get("EPD_DONE_COUNT") != done:
                return self.get("EPD_ERROR")
        pytest.fail(f"no answer, phase {self.get('EPD_PHASE')}")

    def outputs(self):
        return self.sim.io("pru0")

    def gpo(self):
        return self.sim.registers("pru0")[30] & 0xFFFFF


def as_tuples(log):
    return [(command, data) for command, data in log]


def test_sequence_and_timing(firmware):
    rig = Rig(firmware)
    frame = bytes([0x00, 0xFF, 0xA5, 0x5A, 0x80, 0x01]) + \
        random.Random(1).randbytes(58)
    assert rig.run(frame) == 0
    assert as_tuples(rig.panel.log) == \
        INIT + [(0x10, list(frame))] + FINISH
    assert rig.panel.problems == []
    print(rig.panel.min_ns)
    assert set(rig.panel.min_ns) == {
        "CS high", "CS low to CLK", "CLK period", "CLK low", "CLK high",
        "DIN setup", "DIN hold", "CLK to CS high"}
    # supply on, reset pulse, supply off
    assert [level for _, level in rig.panel.power] == [1, 0, 1, 0]
    assert rig.gpo() == 0
    assert rig.get("EPD_CMD") == 0 and rig.get("EPD_PHASE") == 0
    assert 1480 < rig.get("EPD_MS_REFRESH") < 1520
    assert 35 < rig.get("EPD_MS_PWR_ON") < 50


def test_second_frame(firmware):
    rig = Rig(firmware)
    assert rig.run(b"\x12\x34") == 0
    rig.panel.log.clear()
    assert rig.run(b"\x65\x00\x31") == 0
    assert as_tuples(rig.panel.log) == \
        INIT + [(0x10, [0x65, 0x00, 0x31])] + FINISH
    assert rig.get("EPD_DONE_COUNT") == 2


def test_busy_stuck_switches_the_supply_off(firmware):
    rig = Rig(firmware, {**BUSY, 0x04: None})
    assert rig.run(b"\x11") == ASM["EPD_ERR_BUSY"]
    assert rig.get("EPD_PHASE") == ASM["EPD_PH_INIT"]
    assert rig.gpo() == 0
    assert 0x12 not in [command for command, _ in rig.panel.log]


def test_missing_refresh_is_reported(firmware):
    """BUSY not wired or stuck high: the refresh seems to take no time"""
    rig = Rig(firmware, {})
    assert rig.run(b"\x11") == ASM["EPD_ERR_SHORT"]
    assert as_tuples(rig.panel.log)[-1] == (0x07, [0xA5])
    assert rig.gpo() == 0


@pytest.mark.parametrize("frame, command", [(b"", 1), (b"\x11", 9)])
def test_bad_request(firmware, frame, command):
    rig = Rig(firmware)
    assert rig.run(frame, command) == ASM["EPD_ERR_ARG"]
    assert rig.panel.log == [] and rig.panel.power == []


def test_model_rejects_fast_clock():
    """The model must be able to fail: short pads and a 333 MHz core clock
    instead of 200 MHz leave the panel too little setup time."""
    rig = Rig(build("sim_fast", MS_LOOPS=MS_LOOPS, SPI_PAD=1), ns=3)
    rig.run(b"\x5A\xA5")
    assert any(p.startswith("DIN setup") for p in rig.panel.problems)


def test_length_counter_is_32_bit(firmware):
    """step the byte counter over the 16-bit border inside the data phase"""
    rig = Rig(firmware)
    rig.sim.memory.write(FRAME, bytes(preview.draw()))
    rig.put("EPD_FRAME_ADDR", FRAME)
    rig.put("EPD_FRAME_LEN", 192000)
    rig.put("EPD_CMD", 1)
    while not (rig.panel.log and rig.panel.log[-1][0] == 0x10
               and rig.panel.log[-1][1]):
        rig.sim.step("pru0", 200)
    regs = rig.sim._get_core("pru0").registers.regs
    assert 191990 < regs[18] < 192000
    regs[18] = 0x10002
    rig.sim.step("pru0", 2000)
    assert 0xFF00 < regs[18] < 0x10000
    assert rig.get("EPD_PHASE") == ASM["EPD_PH_DATA"]


PARTS = 14


@pytest.mark.parametrize("part", range(PARTS))
def test_whole_test_pattern(part):
    """All 192000 bytes arrive unchanged, in parts that can run in parallel.
    The clock is shortened to save time."""
    size = -(-192000 // PARTS)
    frame = preview.draw()[part * size:(part + 1) * size]
    rig = Rig(build(f"sim_part{part}", MS_LOOPS=MS_LOOPS, SPI_PAD=1), {},
              check_timing=False)
    # without BUSY times the firmware reports a missing refresh
    assert rig.run(frame, max_steps=10_000_000) == ASM["EPD_ERR_SHORT"]
    command, data = rig.panel.log[len(INIT)]
    assert command == 0x10 and bytes(data) == frame
    assert rig.panel.problems == []


def test_pattern_uses_only_panel_colours():
    frame = preview.draw()
    assert len(frame) == 192000
    codes = {code for byte in frame for code in (byte >> 4, byte & 15)}
    assert codes == {0, 1, 2, 3, 5, 6}


def test_shared_definitions_agree():
    header = defines(ROOT / "mcuplus/epd_shared.h",
                     r"^#define\s+(EPD_\w+)\s+(\w+)")
    assert header == ASM

# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""Model of the e-paper HAT for the pru-simulator: decodes the SPI pins,
drives BUSY and records everything the datasheet forbids (chapter 7-3-2 of
the 7.3inch e-Paper (E) user manual)."""
from pru_io.device_model import PUSH_PULL, DeviceModel

DC, RST, DIN, CLK, CS, BUSY = 3, 5, 13, 16, 17, 15
# minimum times in ns
T_CSS, T_CSH, T_CHW, T_CYC, T_HIGH, T_LOW, T_SETUP, T_HOLD = \
    60, 65, 40, 50, 25, 25, 30, 30


class Panel(DeviceModel):
    name = "epd7in3e"
    nets = {BUSY: PUSH_PULL}

    def __init__(self, busy_cycles, check_timing=True, ns=5):
        """busy_cycles: {command: cycles BUSY stays low, None = for ever}
        ns: length of a PRU cycle, 5 at 200 MHz"""
        self.ns = ns
        self.busy_cycles = busy_cycles
        # BUSY that ends by itself needs a look at every cycle (7 x slower)
        self.time_driven = bool(busy_cycles)
        self.check_timing = check_timing
        self.reset()

    def reset(self):
        self.log = []           # [command, [data bytes]]
        self.power = []         # (cycle, RST level)
        self.problems = []
        self.min_ns = {}
        self.pins = 0
        self.busy_until = 0
        self.bits = []
        self.dc_bits = set()
        self.at = {}
        self.pending = None

    def level(self, bus, pin):
        return bus >> pin & 1

    def gap(self, name, cycle, since, minimum):
        if since not in self.at:
            return
        ns = (cycle - self.at[since]) * self.ns
        self.min_ns[name] = min(ns, self.min_ns.get(name, ns))
        if self.check_timing and ns < minimum:
            self.problems.append(f"{name} {ns} ns < {minimum} ns")

    def tick(self, cycle, bus):
        changed = bus ^ self.pins
        self.pins = bus
        if changed & (1 << RST | 1 << DC | 1 << DIN | 1 << CLK | 1 << CS):
            self.edges(cycle, bus, changed)
        busy = self.busy_until is None or cycle < self.busy_until
        return 1 << BUSY, 0 if busy else 1 << BUSY

    def edges(self, cycle, bus, changed):
        def rise(pin):
            return changed >> pin & 1 and bus >> pin & 1

        def fall(pin):
            return changed >> pin & 1 and not bus >> pin & 1

        if changed >> RST & 1:
            self.power.append((cycle, self.level(bus, RST)))
        if fall(CS):
            if self.level(bus, CLK):
                self.problems.append("CS fell while CLK was high")
            self.gap("CS high", cycle, "cs_rise", T_CHW)
            self.at["cs_fall"] = cycle
            self.at.pop("clk_rise", None)
            self.at.pop("clk_fall", None)
            self.bits, self.dc_bits = [], set()
        selected = not self.level(bus, CS) and self.level(bus, RST)
        if changed >> DIN & 1:
            if selected and self.level(bus, CLK):
                self.problems.append("DIN changed while CLK was high")
            if selected:
                self.gap("DIN hold", cycle, "clk_rise", T_HOLD)
            self.at["din"] = cycle
        if changed >> DC & 1:
            if selected:
                self.problems.append("DC changed inside a byte")
        if rise(CLK) and selected:
            if not self.bits:
                self.gap("CS low to CLK", cycle, "cs_fall", T_CSS)
            self.gap("CLK period", cycle, "clk_rise", T_CYC)
            self.gap("CLK low", cycle, "clk_fall", T_LOW)
            self.gap("DIN setup", cycle, "din", T_SETUP)
            self.at["clk_rise"] = cycle
            self.bits.append(self.level(bus, DIN))
            self.dc_bits.add(self.level(bus, DC))
        if fall(CLK) and selected:
            self.gap("CLK high", cycle, "clk_rise", T_HIGH)
            self.at["clk_fall"] = cycle
        if rise(CS):
            self.gap("CLK to CS high", cycle, "clk_rise", T_CSH)
            self.at["cs_rise"] = cycle
            if self.level(bus, RST) and self.bits:
                self.byte(cycle)

    def byte(self, cycle):
        if len(self.bits) != 8 or len(self.dc_bits) != 1:
            self.problems.append(f"broken byte: {self.bits}")
            return
        if self.busy_until is None or cycle < self.busy_until:
            self.problems.append("byte sent while BUSY")
        value = int("".join(map(str, self.bits)), 2)
        if self.dc_bits == {1}:
            if not self.log:
                self.problems.append("data before any command")
                return
            self.log[-1][1].append(value)
        else:
            self.log.append([value, []])
        # 0x12 and 0x02 start with their data byte, 0x04 at once
        command, data = self.log[-1]
        if command == 0x04 or (command in (0x02, 0x12) and len(data) == 1):
            length = self.busy_cycles.get(command, 0)
            self.busy_until = None if length is None else cycle + length

    def faults(self):
        return self.problems

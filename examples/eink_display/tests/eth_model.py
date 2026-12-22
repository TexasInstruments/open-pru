# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""Models of the ICSSG Ethernet FIFOs for the pru-simulator, as the board-
tested electronica example uses them:
RX_L2: 64-byte double buffer, bank A (XFR 20) and B (XFR 21), write position
in byte 64 of the XIN, end of frame on R31 bit 20 until it is cleared.
TX_L2: XFR 40, fill level in byte 2 of the status, end of frame command."""
from xfr.accelerator import Accelerator

NS_PER_CYCLE = 3
NS_PER_BYTE = 8                 # 1 Gbit/s


class RxFifo:
    """Frames on the wire: list of (start time in ns, bytes incl. FCS)."""

    def __init__(self, core):
        self.core, self.frames = core, []
        self.buffer = bytearray(64)
        self.count = 0          # bytes of the current frame in the FIFO
        self.eof = False
        self.lost = 0           # frames that began before the last was cleared
        self.gaps = []          # cycles from EOF to the clear
        self.late_resets = 0    # resets without a finished frame
        for xid in (20, 21):
            core.accelerators[xid] = Bank(self, xid)
        port = core.io_port
        read, write = port.read_r31, port.write_r31
        port.read_r31 = lambda cycle=None: (
            self.update() or read(cycle) | self.eof << 20)
        port.write_r31 = lambda value: (self.command(value), write(value))

    @property
    def now(self):
        return self.core.counters.cycles * NS_PER_CYCLE

    def add(self, start, frame):
        self.frames.append((start, frame + b"\xEE\xEE\xEE\xEE"))
        return start + (len(frame) + 4 + 8 + 12) * NS_PER_BYTE

    def update(self):
        while self.frames and not self.eof:
            start, data = self.frames[0]
            arrived = min(len(data), (self.now - start) // NS_PER_BYTE)
            if arrived <= self.count:
                return
            for i in range(self.count, arrived):
                self.buffer[i % 64] = data[i]
            self.count = arrived
            if arrived == len(data):
                self.eof = True
                self.eof_at = start + len(data) * NS_PER_BYTE

    def command(self, value):
        if value >> 16 & 0xF4 == 0xF4 and not self.eof:
            self.late_resets += 1
        elif value >> 16 & 0xF4 == 0xF4:
            self.gaps.append((self.now - self.eof_at) / NS_PER_CYCLE)
            self.eof, self.count = False, 0
            self.frames.pop(0)
            while self.frames and self.frames[0][0] < self.now:
                self.frames.pop(0)
                self.lost += 1


class Bank(Accelerator):
    DEVICE_ID = 20

    def __init__(self, fifo, xid):
        self.fifo, self.DEVICE_ID = fifo, xid

    def xin(self, start_reg, length, start_byte=0):
        assert (start_reg, length) == (2, 65)
        self.fifo.update()
        start = 32 * (self.DEVICE_ID - 20)
        bank = bytes(self.fifo.buffer[start:start + 32])
        return bank + b"\xAA" * 32 + bytes([self.fifo.count % 64])

    def xout(self, *args):
        raise AssertionError("RX_L2 is read only")

    xchg = xout

    def reset(self):
        pass


class TxFifo(Accelerator):
    DEVICE_ID = 40

    def __init__(self, core):
        self.core, self.sent, self.data, self.empty_at = core, [], b"", 0
        self.underrun = False
        core.accelerators[40] = self
        write = core.io_port.write_r31
        core.io_port.write_r31 = lambda value: (self.command(value),
                                                write(value))

    @property
    def now(self):
        return self.core.counters.cycles * NS_PER_CYCLE

    def level(self):
        return max(0, (self.empty_at - self.now + 7) // NS_PER_BYTE)

    def xin(self, start_reg, length, start_byte=0):
        return bytes([0, 0, self.level(), 0])[:length]

    def xout(self, start_reg, data, start_byte=0):
        assert start_reg == 2 and self.level() + len(data) <= 64
        # TX_L1 holds another 40 bytes
        if self.data and self.now > self.empty_at + 40 * NS_PER_BYTE:
            self.underrun = True
        self.data += data
        self.empty_at = max(self.now, self.empty_at) + \
            len(data) * NS_PER_BYTE

    def command(self, value):
        if value >> 16 == 0x2C00:
            self.sent.append(self.data)
            self.data = b""

    def xchg(self, *args):
        raise AssertionError

    def reset(self):
        pass

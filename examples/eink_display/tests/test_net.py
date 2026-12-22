# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""Image upload: PRU1 receiver and PRU0 sender in the pru-simulator, and the
R5F logic (upload.c) on the PC."""
import os
import pathlib
import random
import re
import sys
import zlib

import pytest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tests"), os.environ.get(
    "PRU_SIM_DIR", str(pathlib.Path.home() / "GitHub/pru-simulator"))]

from board_logic import (MAC, NET, SIZE, Board, defines, frame,  # noqa: E402
                         payload, reply_fields)
from eth_model import RxFifo, TxFifo                            # noqa: E402
from simulator import Simulator                                 # noqa: E402

CFG = pathlib.Path(sys.path[1]) / "config/memory_am243x.cfg"
SHM, BUFFER = 0x10000, 0x70100000
CHUNK, REQUEST = NET["NET_T_CHUNK"], NET["NET_T_REQUEST"]
R = {k: v for k, v in NET.items() if k.startswith("NET_R_")}
GAP = 180000


def simulate(core):
    sim = Simulator(str(CFG))
    elf = ROOT / (f"firmware/am243x-lp/icss_g1_{core}_fw/ti-pru-cgt/generated/"
                  f"eink_display_am243x-lp_icss_g1_{core}_fw.out")
    assert sim.load_elf(core, elf.read_bytes()) == []
    return sim, sim._get_core(core)


class Receiver:
    def __init__(self, upload=0x1234):
        self.sim, self.core = simulate("pru1")
        self.fifo = RxFifo(self.core)
        self.sim.memory.write(BUFFER, b"\x99" * SIZE)
        self.put("NETM_RX_ADDR", BUFFER)
        self.put("NETM_RX_ID", upload)
        self.sim.step("pru1", 300)
        assert self.get("NETM_RX_READY") == NET["NET_MAGIC"]

    def get(self, name):
        return int.from_bytes(
            self.sim.memory_read(SHM + NET[name], 4), "little")

    def put(self, name, value):
        self.sim.memory.write(SHM + NET[name], value.to_bytes(4, "little"))

    def run(self, frames):
        """back to back at wire rate, the shortest gap that is allowed"""
        start = self.fifo.now + 100
        for data in frames:
            start = self.fifo.add(start, data)
        while self.fifo.frames:
            state = self.sim.step("pru1", 500)
            assert state["fault"] is None and not state["halted"]
        self.sim.step("pru1", 100)
        assert self.fifo.lost == 0
        assert self.fifo.late_resets == 1       # the one at start-up

    def counters(self):
        return [self.get(f"NETM_{n}") for n in
                ("FRAMES", "CHUNKS", "FOREIGN", "BAD", "STALE", "REQ_LOST")]


def chunk(index, data, upload=0x1234, **kwargs):
    return frame(payload(CHUNK, index, upload, data=data), **kwargs)


def test_chunks_back_to_back():
    rx = Receiver()
    rng = random.Random(1)
    data = {i: rng.randbytes(1280) for i in (0, 149, 7, 8, 9, 100)}
    rx.run([chunk(i, d, dst=MAC if i == 7 else b"\xff" * 6)
            for i, d in data.items()])
    got = rx.sim.memory_read(SHM + NET["NETM_GOT"], 152)
    assert [i for i in range(152) if got[i]] == sorted(data)
    memory = rx.sim.memory_read(BUFFER, SIZE)
    for i in range(150):
        assert memory[i * 1280:][:1280] == data.get(i, b"\x99" * 1280), i
    assert rx.counters() == [6, 6, 0, 0, 0, 0]
    print("cycles from EOF to clear", max(rx.fifo.gaps))
    # preamble and gap (20 bytes) and 32 bytes of the next frame
    assert max(rx.fifo.gaps) < 60


def test_other_traffic_is_ignored():
    rx = Receiver()
    good = chunk(3, b"\x55" * 1280)
    arp = b"\xff" * 6 + b"\x0a" * 6 + b"\x08\x06" + bytes(46)
    ipv6 = b"\x33\x33\0\0\0\1" + b"\x0a" * 6 + b"\x86\xdd" + bytes(200)
    foreign = [
        arp, ipv6, good[:14] + b"\x46" + good[15:],         # IP options
        good[:23] + b"\x06" + good[24:],                    # TCP
        chunk(3, bytes(1280), dst=b"\x02\0\x5d\x4d\0\x02"),   # other MAC
        chunk(3, bytes(1280), dst=b"\xff" * 5 + b"\xfe"),
        chunk(3, bytes(1280), dst_port=5006),
        good[:42] + b"\0\0" + good[44:],                    # magic
        frame(b"hello"),
    ]
    bad = [
        chunk(150, bytes(1280)), chunk(65535, bytes(1280)),
        good[:44] + b"\x02" + good[45:],                    # version
        good[:45] + b"\x07" + good[46:],                    # type
        chunk(3, bytes(1279)), chunk(3, bytes(1300)),       # length
        good[:700],                                         # cut short
        good[:64], good[:20],
    ]
    stale = [chunk(3, bytes(1280), upload=0x1235)]
    rx.run(foreign + bad + stale + [good])
    assert rx.counters() == [len(foreign + bad + stale) + 1, 1, len(foreign),
                             len(bad), 1, 0]
    assert rx.sim.memory_read(BUFFER + 3 * 1280, 1280) == b"\x55" * 1280
    got = rx.sim.memory_read(SHM + NET["NETM_GOT"], 152)
    assert [i for i in range(152) if got[i]] == [3]


def test_closed_upload_takes_nothing():
    rx = Receiver(upload=0)
    rx.run([chunk(0, bytes(1280), upload=0), chunk(1, bytes(1280))])
    assert rx.counters() == [2, 0, 0, 0, 2, 0]
    assert rx.sim.memory_read(BUFFER, SIZE) == b"\x99" * SIZE


def test_request_mailbox():
    rx = Receiver()
    first = frame(payload(REQUEST, 1, 5, 0xAABBCCDD, 1, 2))
    second = frame(payload(REQUEST, 1, 6))
    rx.run([first, second])
    assert rx.get("NETM_REQ_FULL") == 1
    assert rx.sim.memory_read(SHM + NET["NETM_REQ"], 64) == first
    assert rx.counters() == [2, 0, 0, 0, 0, 1]
    rx.put("NETM_REQ_FULL", 0)
    rx.run([second])
    assert rx.sim.memory_read(SHM + NET["NETM_REQ"], 64) == second


def test_sender():
    sim, core = simulate("pru0")
    tx = TxFifo(core)
    sim.step("pru0", 300)
    frames = [random.Random(i).randbytes(128) for i in range(3)]
    for data in frames:
        sim.memory.write(SHM + NET["NETM_TX"], data)
        sim.memory.write(SHM + NET["NETM_TX_GO"], b"\1\0\0\0")
        sim.step("pru0", 3000)
        assert sim.memory_read(SHM + NET["NETM_TX_GO"], 4) == bytes(4)
    assert tx.sent == frames and not tx.underrun
    assert sim.memory_read(SHM + NET["NETM_TX_COUNT"], 1) == b"\3"


# ---- upload.c -------------------------------------------------------------

def ask(board, cmd, upload=0, now=0, crc=0, flags=0):
    raw = board.frame(frame(payload(REQUEST, cmd, upload, 77, crc, flags)),
                      now)
    out = reply_fields(raw)
    assert out["token"] == 77 and out["id"] == upload
    return out


STATUS, BEGIN, COMMIT, NOW = (NET[f"NET_CMD_{n}"] for n in
                              ("STATUS", "BEGIN", "COMMIT", "NOW"))


def send(board, upload, image, now=0, flags=0, skip=()):
    assert ask(board, BEGIN, upload, now)["result"] == R["NET_R_OK"]
    for i in range(150):
        if i not in skip:
            board.chunk(payload(CHUNK, i, upload,
                                data=image[i * 1280:][:1280]))
    return ask(board, COMMIT, upload, now, zlib.crc32(image), flags)


def picture(seed):
    return random.Random(seed).randbytes(SIZE)


def test_reply_headers():
    board = Board()
    raw = board.frame(frame(payload(REQUEST, STATUS, 0), port=54321), 0)
    assert raw[:14] == b"\x0a\x0b\x0c\x0d\x0e\x0f" + MAC + b"\x08\x00"
    words = [int.from_bytes(raw[i:i + 2], "big") for i in range(14, 34, 2)]
    total = sum(words)
    while total >> 16:
        total = (total & 0xFFFF) + (total >> 16)
    assert total == 0xFFFF                                  # IP checksum
    assert words[1] == 114 and raw[23] == 17
    assert raw[26:34] == bytes([192, 168, 1, 240, 192, 168, 1, 11])
    assert raw[34:42] == (5005).to_bytes(2, "big") + \
        (54321).to_bytes(2, "big") + (94).to_bytes(2, "big") + b"\0\0"
    raw = board.frame(frame(payload(REQUEST, STATUS, 0),
                            ip=(10, 1, 2, 240)), 0)
    assert raw[26:30] == bytes([10, 1, 2, 241])


def test_missing_and_damaged_chunks():
    board, image = Board(), picture(1)
    out = send(board, 9, image, skip=(0, 8, 149))
    assert (out["result"], out["missing"], out["list"]) == \
        (R["NET_R_MISSING"], 3, [0, 8, 149])
    for i in (0, 8, 149):
        board.chunk(payload(CHUNK, i, 9, data=bytes(1280)))
    assert ask(board, COMMIT, 9, crc=zlib.crc32(image))["result"] == \
        R["NET_R_CRC"]
    assert len(ask(board, COMMIT, 9)["list"]) == 150        # start again
    assert send(board, 9, image)["result"] == R["NET_R_OK"]
    assert board.open_id == 0


def test_repeated_requests_change_nothing():
    board, image = Board(), picture(1)
    send(board, 9, image, skip=(5,))
    assert ask(board, BEGIN, 9)["result"] == R["NET_R_OK"]  # late duplicate
    board.chunk(payload(CHUNK, 5, 9, data=image[5 * 1280:][:1280]))
    crc = zlib.crc32(image)
    for _ in range(2):
        assert ask(board, COMMIT, 9, crc=crc)["result"] == R["NET_R_OK"]
    assert ask(board, BEGIN, 9)["state"] == NET["NET_S_WAITING"]
    assert board.poll(GAP) == image


def test_damaged_requests_get_no_answer():
    """any flipped bit after the type; the image must not be lost for it"""
    board, image = Board(), picture(1)
    send(board, 9, image, skip=(5,))
    good = payload(REQUEST, COMMIT, 9, 1, zlib.crc32(image))
    for bit in range(8 * 4, 8 * 22):
        damaged = int.from_bytes(good, "little") ^ 1 << bit
        assert board.frame(frame(damaged.to_bytes(22, "little")), 0) is None
    board.chunk(payload(CHUNK, 5, 9, data=image[5 * 1280:][:1280]))
    assert reply_fields(board.frame(frame(good), 0))["result"] == \
        R["NET_R_OK"]


def test_never_shows_a_half_replaced_image():
    board, a, b = Board(), picture(1), picture(2)
    send(board, 1, a)
    out = send(board, 2, b, skip=range(75, 150))
    assert out["state"] == NET["NET_S_IDLE"]
    assert board.poll(2 * GAP) is None
    for i in range(75, 150):
        board.chunk(payload(CHUNK, i, 2, data=b[i * 1280:][:1280]))
    ask(board, COMMIT, 2, crc=zlib.crc32(b))
    assert board.poll(2 * GAP) == b


def test_reads_the_image_from_memory_not_from_the_cache():
    board = Board()
    send(board, 1, picture(1), skip=(3,))
    assert board.synced == 0
    send(board, 2, picture(2))
    assert board.synced == 1


def test_errors():
    board = Board()
    assert ask(board, 99)["result"] == R["NET_R_ARG"]
    assert ask(board, BEGIN, 0)["result"] == R["NET_R_ARG"]
    assert ask(board, COMMIT, 0)["result"] == R["NET_R_ID"]
    assert ask(board, COMMIT, 4)["result"] == R["NET_R_ID"]


def test_three_minutes_between_refreshes():
    board, a, b, c = Board(now=1000), picture(1), picture(2), picture(3)
    assert send(board, 1, a, now=2000)["wait_ms"] == GAP - 1000
    assert board.poll(1000 + GAP - 1) is None
    assert board.poll(1000 + GAP) == a
    now = 500_000
    out = send(board, 2, b, now=now)                # while a is refreshing
    assert out["state"] == NET["NET_S_SHOWING"] and board.poll(now) is None
    assert bytes(board.image[0]) == a               # the shown one is safe
    board.shown(now)
    out = ask(board, STATUS, now=now + 10)
    assert (out["state"], out["wait_ms"], out["shown"], out["shown_id"]) == \
        (NET["NET_S_WAITING"], GAP - 10, 1, 1)
    send(board, 3, c, now=now + 20)                 # replaces b
    assert board.poll(now + GAP - 1) is None
    assert board.poll(now + GAP) == c
    board.shown(now + GAP, error=2)
    out = ask(board, STATUS, now=now + GAP)
    assert (out["state"], out["error"], out["shown_id"]) == \
        (NET["NET_S_IDLE"], 2, 3)
    assert board.poll(now + 9 * GAP) is None


def test_show_now():
    board, a, b = Board(), picture(1), picture(2)
    assert send(board, 1, a, flags=1)["wait_ms"] == 0
    assert board.poll(1) == a
    send(board, 2, b)
    ask(board, NOW)
    assert board.poll(2) is None                    # never interrupts
    board.shown(3)
    assert board.poll(4) == b
    board.shown(5)
    ask(board, NOW)                                 # nothing waits
    assert send(board, 3, a, now=6)["wait_ms"] == GAP - 1


def test_shared_definitions_agree():
    asm = defines(ROOT / "firmware/net_shared.inc",
                  r"^(NETM?_\w+)\s+\.set\s+(\w+)")
    assert asm and asm.items() <= NET.items()
    names = re.findall(r"^#define\s+(NETM_\w+)",
                       (ROOT / "mcuplus/net_shared.h").read_text(), re.M)
    assert set(names) <= set(asm)

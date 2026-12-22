#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""A board on a UDP socket: the real upload.c behind a bad network.

fake_board.py [--loss P] [--damage P] [--repeat P] [--speed N] [--save FILE]
prints its port, then a line per image shown. --speed 1000 lets 180 s pass
in 0.18 s; a refresh takes 26 s of that time."""
import argparse
import random
import socket
import struct
import time
import zlib

from board_logic import NET, Board, frame

p = argparse.ArgumentParser()
p.add_argument("--port", type=int, default=0)
p.add_argument("--loss", type=float, default=0)
p.add_argument("--damage", type=float, default=0)
p.add_argument("--repeat", type=float, default=0)
p.add_argument("--speed", type=float, default=1)
p.add_argument("--save")
a = p.parse_args()

rng = random.Random(1)
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
sock.bind(("127.0.0.1", a.port))
sock.settimeout(0.002)
print("port", sock.getsockname()[1], flush=True)
start = time.monotonic()
board, ends = Board(), None


def now():
    return int((time.monotonic() - start) * 1000 * a.speed)


while True:
    image = board.poll(now())
    if image:
        if a.save:
            with open(a.save, "wb") as f:
                f.write(image)
        print("shown", f"{zlib.crc32(image):08x}", flush=True)
        ends, board.u.phase = now() + 26000, 5
    if ends and now() >= ends:
        board.shown(now())
        ends, board.u.phase = None, 0
    try:
        data, sender = sock.recvfrom(2048)
    except TimeoutError:
        continue
    if rng.random() < a.loss:
        continue
    for _ in range(2 if rng.random() < a.repeat else 1):
        magic, version, kind = struct.unpack_from("<HBB", data)
        if (magic, version) != (NET["NET_MAGIC"], NET["NET_VERSION"]):
            continue
        if kind == NET["NET_T_CHUNK"] and len(data) == 1302:
            if rng.random() < a.damage:
                i = rng.randrange(22, 1302)
                data = data[:i] + bytes([data[i] ^ 0x10]) + data[i + 1:]
            board.chunk(data)
        elif kind == NET["NET_T_REQUEST"] and len(data) == 22:
            if rng.random() < a.damage * 50:            # far fewer than chunks
                bit = rng.randrange(8 * 4, 8 * 22)
                data = (int.from_bytes(data, "little") ^ 1 << bit).to_bytes(
                    22, "little")
            reply = board.frame(frame(data, port=sender[1]), now())
            if reply and rng.random() >= a.loss:
                sock.sendto(reply[42:], sender)

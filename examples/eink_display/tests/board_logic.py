# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""mcuplus/upload.c compiled for the PC, and frames to talk to it."""
import ctypes
import pathlib
import re
import struct
import subprocess
import tempfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
SIZE = 192000


def defines(path, pattern):
    return {name: int(value, 0) for name, value
            in re.findall(pattern, path.read_text(), re.M)}


NET = defines(ROOT / "mcuplus/net_shared.h",
              r"^#define\s+(NETM?_\w+)\s+(\w+)")
OPEN = ctypes.CFUNCTYPE(None, ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32)
SYNC = ctypes.CFUNCTYPE(None, ctypes.POINTER(ctypes.c_uint8), ctypes.c_uint32)
MAC = NET["NET_MAC_LO"].to_bytes(4, "little") + \
    NET["NET_MAC_HI"].to_bytes(2, "little")


class CUpload(ctypes.Structure):
    _fields_ = [("buf", ctypes.POINTER(ctypes.c_uint8) * 2),
                ("got", ctypes.POINTER(ctypes.c_uint8)),
                ("open", OPEN), ("sync", SYNC), ("phase", ctypes.c_uint8),
                ("private", ctypes.c_uint64 * 16)]


def load():
    folder = tempfile.TemporaryDirectory()
    out = pathlib.Path(folder.name) / "upload.so"
    out.parent.mkdir(exist_ok=True)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-fsanitize=undefined", "-fno-sanitize-recover",
                    "-shared", "-fPIC", "-o", str(out),
                    str(ROOT / "mcuplus/upload.c")], check=True)
    lib = ctypes.CDLL(str(out))
    folder.cleanup()
    lib.upload_poll.restype = ctypes.c_void_p
    return lib


class Board:
    """The R5F: upload.c with memory standing in for the PRUs."""

    def __init__(self, now=0):
        self.lib = load()
        self.image = [ctypes.create_string_buffer(SIZE) for _ in range(2)]
        self.got = ctypes.create_string_buffer(NET["NET_CHUNKS"])
        self.open_id, self.rx = 0, None
        self.opened = 0
        self.synced = 0
        self.u = CUpload()
        for i in range(2):
            self.u.buf[i] = ctypes.cast(self.image[i],
                                        ctypes.POINTER(ctypes.c_uint8))
        self.u.got = ctypes.cast(self.got, ctypes.POINTER(ctypes.c_uint8))
        self.u.open = OPEN(self._open)
        self.u.sync = SYNC(self._sync)
        self.lib.upload_init(ctypes.byref(self.u), ctypes.c_uint64(now))

    def _open(self, buf, upload):
        self.open_id = upload
        self.opened += 1
        address = ctypes.cast(buf, ctypes.c_void_p).value
        self.rx = [ctypes.addressof(i) for i in self.image].index(address)
        ctypes.memset(self.got, 0, len(self.got))

    def _sync(self, buf, size):
        assert size == SIZE
        self.synced += 1

    def chunk(self, payload):
        """What ICSSG1 PRU1 does with the UDP payload of a chunk."""
        index, upload = struct.unpack_from("<HI", payload, 4)
        if upload == self.open_id != 0 and index < NET["NET_CHUNKS"]:
            ctypes.memmove(ctypes.addressof(self.image[self.rx]) +
                           index * NET["NET_CHUNK_BYTES"], payload[22:], 1280)
            self.got[index] = 1

    def frame(self, frame, now):
        """the reply, or None if the board stays silent"""
        reply = ctypes.create_string_buffer(NET["NET_REPLY_BYTES"])
        answered = self.lib.upload_request(ctypes.byref(self.u), frame, reply,
                                           ctypes.c_uint64(now))
        return reply.raw if answered else None

    def poll(self, now):
        """bytes of the image to show, or None"""
        address = self.lib.upload_poll(ctypes.byref(self.u),
                                       ctypes.c_uint64(now))
        return ctypes.string_at(address, SIZE) if address else None

    def shown(self, now, error=0, refresh_ms=26000):
        self.lib.upload_shown(ctypes.byref(self.u), ctypes.c_uint64(now),
                              error, refresh_ms)


def payload(kind, field, upload, token=0, arg0=0, arg1=0, data=b""):
    head = struct.pack("<HBBHIIIH", NET["NET_MAGIC"], NET["NET_VERSION"],
                       kind, field, upload, token, arg0, arg1)
    check = zlib.crc32(head) & 0xFFFF if kind == NET["NET_T_REQUEST"] else 0
    return head + struct.pack("<H", check) + data


def frame(udp_payload, ip=(192, 168, 1, 11), port=40000, dst=b"\xff" * 6,
          dst_port=None):
    """The Ethernet frame the PC's kernel would send (no FCS)."""
    udp = struct.pack(">HHHH", port, dst_port or NET["NET_PORT"],
                      8 + len(udp_payload), 0) + udp_payload
    header = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(udp), 7, 0x4000,
                         64, 17, 0, bytes(ip), bytes(ip[:3]) + b"\xff")
    return (dst + b"\x0a\x0b\x0c\x0d\x0e\x0f" + b"\x08\x00" + header +
            udp).ljust(60, b"\0")


def reply_fields(raw):
    names = ("result", "id", "token")
    out = dict(zip(names, struct.unpack_from("<HII", raw, 46)))
    out["state"], out["phase"], out["error"], out["wait_ms"], out["shown"], \
        out["missing"], _, out["shown_id"], out["refresh_ms"] = \
        struct.unpack_from("<BBHIIHHII", raw, 56)
    bitmap = int.from_bytes(raw[80:100], "little")
    out["list"] = [i for i in range(160) if bitmap >> i & 1]
    return out

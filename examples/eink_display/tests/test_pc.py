# SPDX-License-Identifier: BSD-3-Clause
# Copyright (C) 2026 Texas Instruments Incorporated - http://www.ti.com/
"""The real PC program against the real upload.c behind a bad network."""
import os
import pathlib
import signal
import struct
import subprocess
import sys
import time
import zlib

import pytest

ROOT = pathlib.Path(__file__).resolve().parent.parent
EINK = ROOT / "pc_app/target/release/eink"
sys.path[:0] = [str(ROOT / "tests"), str(ROOT / "tools")]

import preview                                              # noqa: E402


class FakeBoard:
    def __init__(self, tmp_path, *options):
        self.saved = tmp_path / "shown.bin"
        self.process = subprocess.Popen(
            [sys.executable, str(ROOT / "tests/fake_board.py"), "--save",
             str(self.saved), *options], stdout=subprocess.PIPE, text=True)
        self.to = "127.0.0.1:" + self.process.stdout.readline().split()[1]

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.terminate()
        self.process.wait()

    def eink(self, *args):
        return subprocess.run([str(EINK), "--to", self.to, *map(str, args)],
                              capture_output=True, text=True, timeout=60)

    def start(self, *args):
        return subprocess.Popen([str(EINK), "--to", self.to, *map(str, args)],
                                stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)


@pytest.fixture
def pattern(tmp_path):
    path = tmp_path / "pattern.bin"
    path.write_bytes(preview.draw())
    return path


@pytest.mark.parametrize("options", [
    [], ["--loss", "0.1"], ["--repeat", "0.5"], ["--damage", "0.002"],
    ["--loss", "0.05", "--repeat", "0.2", "--damage", "0.001"]],
    ids=["clean", "loss", "repeat", "damage", "all"])
def test_image_arrives_unchanged(tmp_path, pattern, options):
    with FakeBoard(tmp_path, "--speed", "500", *options) as board:
        out = board.eink("send", pattern, "--wait")
        assert out.returncode == 0, out.stderr
        assert "Shown, refresh took 26.0 s" in out.stdout
        assert board.saved.read_bytes() == pattern.read_bytes()


def test_waits_three_minutes_unless_told_otherwise(tmp_path, pattern):
    with FakeBoard(tmp_path) as board:
        assert "at the earliest" in board.eink("status").stdout
        out = board.eink("send", pattern).stdout
        assert "it appears in 2:5" in out or "it appears in 3:00" in out
        assert not board.saved.exists()
        assert board.eink("now").returncode == 0
        assert board.process.stdout.readline().startswith("shown")
        assert "refreshing" in board.eink("status").stdout


def test_next_image_right_after_ours(tmp_path, pattern):
    """a refresh takes 2.6 s here"""
    with FakeBoard(tmp_path, "--speed", "10") as board:
        first = board.start("send", pattern, "--now", "--wait")
        assert "refreshing" in first.stdout.readline() + \
            first.stdout.readline()
        board.eink("send", pattern, "--now")
        out, error = first.communicate(timeout=20)
        assert first.returncode == 0 and "Shown" in out, error


def test_short_silence_while_waiting(tmp_path, pattern):
    with FakeBoard(tmp_path, "--speed", "40") as board:     # 180 s in 4.5 s
        send = board.start("send", pattern, "--wait")
        assert "Sent" in send.stdout.readline()
        board.process.send_signal(signal.SIGSTOP)
        time.sleep(2.5)
        board.process.send_signal(signal.SIGCONT)
        out, error = send.communicate(timeout=20)
        assert send.returncode == 0 and "Shown" in out, error


def test_now_without_an_image(tmp_path):
    with FakeBoard(tmp_path) as board:
        out = board.eink("now")
        assert out.returncode == 1 and "no image is waiting" in out.stderr


def fake_ccs(tmp_path, script):
    """a CCS whose loader only notes its arguments and runs `script`"""
    run = tmp_path / "scripting/run.sh"
    run.parent.mkdir()
    run.write_text(f'#!/bin/sh\nprintf "%s\\n" "$@" > {tmp_path}/args\n'
                   f"{script}\n")
    run.chmod(0o755)
    return dict(os.environ, CCS_PATH=str(tmp_path))


def load(board, env, *options):
    return subprocess.run([str(EINK), "--to", board.to, "load", *options],
                          capture_output=True, text=True, timeout=60, env=env)


def test_load_after_power_off(tmp_path):
    program = tmp_path / "program.out"
    program.write_bytes(b"")
    with FakeBoard(tmp_path) as board:
        board.process.send_signal(signal.SIGSTOP)           # does not answer
        env = fake_ccs(tmp_path, f"kill -CONT {board.process.pid}")
        out = load(board, env, "--program", str(program))
        assert out.returncode == 0, out.stderr
        assert "The program runs. Ready" in out.stdout
        js, ccxml, loaded = (tmp_path / "args").read_text().split("\n")[:3]
        assert pathlib.Path(js).samefile(ROOT / "tools/load.js")
        assert pathlib.Path(ccxml).samefile(ROOT / "tools/AM2434_ALX.ccxml")
        assert loaded == str(program)


def test_load_leaves_a_running_program_alone(tmp_path, pattern):
    env = fake_ccs(tmp_path, "true")
    with FakeBoard(tmp_path) as board:
        out = load(board, env, "--program", str(pattern))
        assert out.returncode == 1 and "running already" in out.stderr
        assert not (tmp_path / "args").exists()
        assert load(board, env, "--program", str(pattern),
                    "--again").returncode == 0
        (tmp_path / "args").unlink()
        board.eink("send", pattern, "--now")
        out = load(board, env, "--program", str(pattern), "--again")
        assert out.returncode == 1 and "refreshing" in out.stderr
        assert not (tmp_path / "args").exists()


def test_load_reports_a_failed_loader(tmp_path, pattern):
    with FakeBoard(tmp_path) as board:
        env = fake_ccs(tmp_path, "echo 'Error: no answer' >&2; exit 1")
        out = load(board, env, "--program", str(pattern), "--again")
        assert out.returncode == 1
        assert "Error: no answer" in out.stderr or "USB" in out.stderr
        env["CCS_PATH"] = str(tmp_path / "none")
        out = load(board, env, "--program", str(pattern), "--again")
        assert out.returncode == 1 and "CCS_PATH" in out.stderr


def test_unusable_sizes(tmp_path):
    def png_chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + \
            struct.pack(">I", zlib.crc32(body))
    huge = tmp_path / "huge.png"
    huge.write_bytes(b"\x89PNG\r\n\x1a\n" + png_chunk(
        b"IHDR", struct.pack(">IIBBBBB", 200000, 200000, 8, 2, 0, 0, 0)) +
        png_chunk(b"IDAT", zlib.compress(bytes(100))) +
        png_chunk(b"IEND", b""))
    empty = tmp_path / "empty.ppm"
    empty.write_bytes(b"P6 0 0 255\n")
    for path in (huge, empty):
        out = subprocess.run([str(EINK), "preview", str(path),
                              str(tmp_path / "out.png"), "--scale", "fill"],
                             capture_output=True, text=True, timeout=20)
        assert out.returncode == 1 and path.name in out.stderr, out.stderr


def test_errors_are_explained(tmp_path):
    with FakeBoard(tmp_path) as board:
        for name, data in (("a.bin", b"\x11" * 5), ("b.bin", b"\x44" * 192000),
                           ("c.png", b"no image"), ("d.png", None)):
            path = tmp_path / name
            if data:
                path.write_bytes(data)
            out = board.eink("send", path)
            assert out.returncode == 1 and name in out.stderr
        to = board.to
    out = subprocess.run([str(EINK), "--to", to, "status"],
                         capture_output=True, text=True, timeout=20)
    assert out.returncode == 1 and out.stderr.startswith("eink: ")

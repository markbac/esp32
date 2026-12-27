"""python -m unittest discover -s tools   (no board needed)"""
import contextlib
import io
import json
import os
import struct
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import flash

A, B = "AA:AA:AA:AA:AA:01", "BB:BB:BB:BB:BB:02"


def port(device, serial):
    return SimpleNamespace(device=device, serial_number=serial, vid=0x303A)


class FlashTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / "ESP32"
        (self.root / "tools").mkdir(parents=True)
        self.boot_app0 = self.root / "boot_app0.bin"
        self.boot_app0.write_bytes(b"x" * 8192)
        for name in ("one", "two"):
            self.make_project(name)
        self.save([self.board("Board A", A, "one"), self.board("Board B", B, "two")])
        self.ports = [port("COM4", A)]
        self.mac = A
        self.calls = []
        for name, value in dict(ROOT=self.root, REGISTRY=self.root / "tools/boards.json",
                                BOOT_APP0=self.boot_app0, usb_ports=lambda: self.ports,
                                esptool=self.fake_esptool).items():
            p = mock.patch.object(flash, name, value)
            p.start()
            self.addCleanup(p.stop)
        p = mock.patch.object(flash.time, "sleep")
        p.start()
        self.addCleanup(p.stop)

    def make_project(self, name):
        build = self.root / name / ".pio/build/e"
        build.mkdir(parents=True)
        (self.root / name / "src").mkdir()
        (self.root / name / "src/main.cpp").write_text("x")
        (self.root / name / "platformio.ini").write_text("[env:e]\n")
        rows = [(1, 2, 0x9000, 0x5000), (1, 0, 0xE000, 0x2000),
                (0, 0x10, 0x10000, 0x1000), (0, 0x11, 0x20000, 0x1000)]
        (build / "partitions.bin").write_bytes(b"".join(
            struct.pack("<HBBII16sI", 0x50AA, *r, b"n", 0) for r in rows) + b"\xff" * 32)
        (build / "bootloader.bin").write_bytes(b"b")
        (build / "firmware.bin").write_bytes(b"f" * 100)
        for f in (self.root / name).rglob("*"):
            if f.is_file():
                os.utime(f, (1000, 1000))

    @staticmethod
    def board(name, serial, project):
        return dict(name=name, serial=serial, chip="esp32c5", project=project, env="e")

    def save(self, boards):
        (self.root / "tools/boards.json").write_text(json.dumps({"boards": boards}))

    def fake_esptool(self, *args, capture=False):
        self.calls.append([str(a) for a in args])
        if self.mac is None:
            return 2, "Could not open COM4, Access is denied"
        return 0, f"Connected to ESP32-C5 on COM4:\nBASE MAC:           {self.mac.lower()}\n"

    def run_cli(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = flash.main(list(args))
        return code, out.getvalue()

    def writes(self):
        return [c for c in self.calls if "write-flash" in c]

    def refused(self, text, *args):
        code, out = self.run_cli(*args)
        self.assertEqual(code, 2, out)
        self.assertIn(text, out)
        self.assertEqual(self.writes(), [])

    def test_flashes_the_right_board_and_leaves_settings_alone(self):
        self.assertEqual(self.run_cli("flash", "one")[0], 0)
        (call,) = self.writes()
        self.assertEqual(call[call.index("--port") + 1], "COM4")
        addresses = [x for x in call if x.startswith("0x")]
        self.assertEqual(addresses, ["0x2000", "0x8000", "0xe000", "0x10000"])

    def test_follows_the_serial_when_the_com_number_moves(self):
        self.ports = [port("COM4", B), port("COM9", A.replace(":", ""))]
        self.assertEqual(self.run_cli("flash", "one")[0], 0)
        self.assertIn("COM9", self.writes()[0])

    def test_refuses_wrong_project_for_connected_board(self):
        self.refused("only takes one", "flash", "two")
        self.assertEqual(self.calls, [])

    def test_forcing_the_port_does_not_get_round_it(self):
        self.refused("only takes one", "flash", "two", "--port", "COM4")

    def test_refuses_when_chip_mac_differs(self):
        self.mac = B
        self.refused("not Board A", "flash", "one")

    def test_port_without_serial_is_checked_by_mac(self):
        self.ports = [port("COM7", None)]
        self.assertEqual(self.run_cli("flash", "one", "--port", "COM7")[0], 0)
        self.calls, self.mac = [], B
        self.refused("not Board A", "flash", "one", "--port", "COM7")

    def test_refuses_unregistered_project_and_busy_port(self):
        self.refused("No board is registered", "flash", "three")
        self.mac = None
        self.refused("Eaton", "flash", "one")

    def test_refuses_stale_missing_or_oversized_build(self):
        src = self.root / "one/src/main.cpp"
        os.utime(src, (2000, 2000))
        self.refused("--build", "flash", "one")
        self.assertEqual(self.run_cli("flash", "one", "--as-built")[0], 0)
        os.utime(src, (1000, 1000))
        self.calls = []
        firmware = self.root / "one/.pio/build/e/firmware.bin"
        firmware.write_bytes(b"f" * 0x1001)
        self.refused("slot", "flash", "one")
        firmware.unlink()
        self.refused("No build found", "flash", "one")

    def test_dry_run_writes_nothing(self):
        code, out = self.run_cli("flash", "one", "--dry-run")
        self.assertEqual((code, self.writes()), (0, []))
        self.assertIn("nothing written", out)

    def test_two_boards_for_one_project(self):
        self.save([self.board("Board A", A, "one"), self.board("Board B", B, "one")])
        self.ports = [port("COM4", A), port("COM5", B)]
        self.refused("--board", "flash", "one")
        self.mac = B
        self.assertEqual(self.run_cli("flash", "one", "--board", "board b")[0], 0)
        self.assertIn("COM5", self.writes()[0])

    def test_add_registers_new_board_only(self):
        self.save([self.board("Board B", B, "two")])
        self.assertEqual(self.run_cli("add", "one", "--env", "e", "--name", "New")[0], 0)
        self.assertEqual(flash.load_boards()[1],
                         dict(name="New", serial=A, chip="esp32c5", project="one", env="e"))
        self.refused("exactly one new board", "add", "one", "--env", "e", "--name", "Again")

    def test_bad_registry_is_refused(self):
        self.save([self.board("A", A, "one"), self.board("B", A, "two")])
        self.refused("twice", "flash", "one")
        self.save([self.board("A", "12", "one")])
        self.refused("12 hex", "flash", "one")


if __name__ == "__main__":
    unittest.main()

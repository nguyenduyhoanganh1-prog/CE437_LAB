"""Tests of make_image.py, and of update_client.py against the simulated device.

    python Tests/test_tools.py <simulator.exe>     (run_tests.sh does this)
"""
from __future__ import annotations

import io
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "Tools"))
import make_image  # noqa: E402
import update_client  # noqa: E402

SIMULATOR = Path(sys.argv.pop(1)) if len(sys.argv) > 1 else Path("simulator.exe")


def program(slot: str, size: int = 2048) -> tuple[int, bytes]:
    """A program with a correct vector table and some content."""
    start = make_image.SLOT_ADDRESS[slot] + make_image.HEADER_SIZE
    vectors = struct.pack("<II", 0x20020000, start + 0x189)
    return start, vectors + bytes((i * 5) & 0xFF for i in range(size - len(vectors)))


class MakeImage(unittest.TestCase):
    def test_header(self) -> None:
        image = make_image.build_image("B", *program("B", 2046), 7, make_image.FLAG_HANG)
        self.assertEqual(len(image), 512 + 2048)
        self.assertEqual(struct.unpack_from("<IIHHIII", image),
                         (make_image.MAGIC, zlib.crc32(image[8:48]), 1, 512, 0x08040000, 7, 2048))
        other = make_image.build_image("B", *program("B", 2046), 8, make_image.FLAG_HANG)
        self.assertNotEqual(zlib.crc32(image), zlib.crc32(other))

    def test_refuses_wrong_programs(self) -> None:
        start, code = program("A")
        for slot, address, content, version in (("B", start, code, 1), ("A", start, code[:100], 1),
                                                ("A", start, bytes(130_561), 1), ("A", start, code, 0)):
            with self.assertRaises(ValueError):
                make_image.build_image(slot, address, content, version)

    def test_real_elf_files(self) -> None:
        for slot in "AB":
            elf = ROOT / "LAB05_APP" / f"Slot{slot}" / "LAB05_APP.elf"
            if not elf.exists():
                self.skipTest("application not built")
            start, code = make_image.read_elf(elf)
            self.assertEqual(start, make_image.SLOT_ADDRESS[slot] + 512)
            self.assertEqual(struct.unpack_from("<I", code)[0], 0x20020000)

    def test_not_an_elf_file(self) -> None:
        with self.assertRaises(ValueError):
            make_image.read_elf(Path(__file__))


class Client(unittest.TestCase):
    def setUp(self) -> None:
        self.folder = tempfile.TemporaryDirectory()
        self.log = io.StringIO()
        self.device = update_client.Device(update_client.SimLink(SIMULATOR), self.log, lambda _: None)

    def tearDown(self) -> None:
        self.device.close()
        self.folder.cleanup()

    def image(self, version: int, flags: int = 0, signature: bytes = make_image.SIGNATURE) -> str:
        """Write both files of a version, return the common part of the name."""
        base = Path(self.folder.name) / f"v{version}_{flags}"
        for slot in "AB":
            base.with_name(f"{base.name}_{slot}.img").write_bytes(
                make_image.build_image(slot, *program(slot), version, flags, signature))
        return str(base)

    def install(self, version: int) -> None:
        self.assertTrue(update_client.send_image(self.device, self.image(version)))
        self.device.ask("RESET", rf"selftest=PASS .*WAIT_CONFIRM", 5)
        self.device.ask("CONFIRM LAB5", r"CONFIRM result=ACK")

    def test_install_update_and_downgrade(self) -> None:
        self.install(1)  # Recovery mode, slot A.
        self.install(3)  # Slot B.
        self.assertFalse(update_client.send_image(self.device, self.image(2)))
        self.assertIn("reason=DOWNGRADE", self.log.getvalue())
        self.assertTrue(update_client.send_image(self.device, self.image(2), "force"))

    def test_faulty_transfers(self) -> None:
        self.install(1)
        for mode, reason in (("badcrc", "reason=CRC"), ("missing", "reason=INCOMPLETE")):
            self.assertFalse(update_client.send_image(self.device, self.image(2), mode))
            self.assertIn(reason, self.log.getvalue())
        self.device.ask("ABORT", r"ABORT result=ACK")
        self.assertFalse(update_client.send_image(self.device, self.image(2, 0, b"X" * 16)))
        self.assertIn("STUB_REJECT", self.log.getvalue())
        self.assertFalse(update_client.send_image(self.device, self.image(2), "half"))
        self.device.ask("RESET", r"reason=UPDATE_INTERRUPTED", 5)
        with self.assertRaises(RuntimeError):
            update_client.send_image(self.device, self.image(2), "nonsense")

    def test_rollback(self) -> None:
        self.install(1)
        for flags, reason in ((1, "SELFTEST_FAIL"), (2, "NOT_CONFIRMED")):
            self.assertTrue(update_client.send_image(self.device, self.image(2, flags)))
            self.device.ask("RESET", rf"rollback reason={reason} active=A", 10)
            self.device.wait_for(r"\[APP\] start ver=1 slot=A", 5)

    def test_script(self) -> None:
        script = Path(self.folder.name) / "session.txt"
        script.write_text(f"# comment\n:note T1\n:send {self.image(1)}\nRESET\n:wait 0.5\n"
                          "CONFIRM LAB5\n:wait 0.3\n:quit\nRESET\n", encoding="utf-8")
        self.assertFalse(update_client.run_command(self.device, f":run {script}"))
        self.assertIn("===== T1 =====", self.log.getvalue())
        self.assertIn("CONFIRM result=ACK", self.log.getvalue())
        self.assertTrue(update_client.run_command(self.device, ":run no_such_file"))
        self.assertTrue(update_client.run_command(self.device, ":wait x"))

    def test_lost_answer_is_repeated(self) -> None:
        self.device.ask("BEGIN 1 1024 0", r"result=ACCEPT", 5)
        self.device.ask("DATA 0 0 00112233", r"result=ACK")
        update_client.send_block(self.device, 0, 0, bytes.fromhex("00112233"))
        with self.assertRaises(RuntimeError):
            update_client.send_block(self.device, 1, 8, bytes(4))


if __name__ == "__main__":
    unittest.main(verbosity=0)

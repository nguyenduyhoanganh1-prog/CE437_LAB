"""Terminal and firmware sender for Lab 5. Everything is also written to a log file.

    python Tools/update_client.py --port COM5      over the USB-UART adapter
    python Tools/update_client.py --rtt            over the ST-Link, without an adapter

Type any command of the kit (HELP, INFO, STATUS, CONFIRM LAB5, RESET ...), or:

    :send images/app_v2            choose the file for the free slot and send it
    :send images/app_v2 badcrc     one byte is changed on the way (T3)
    :send images/app_v2 missing    the last block is left out (T3)
    :send images/app_v2 half       stop in the middle, e.g. to press RESET (T6)
    :send images/app_v1 force      lab flag against the downgrade check (T7)
    :run Tools/session_t1_t8.txt   execute the lines of a file
    :wait 3 | :note text           for such files: pause, headline in the log
    :quit
"""
from __future__ import annotations

import argparse
import datetime
import queue
import re
import subprocess
import sys
import threading
import time
import zlib
from pathlib import Path
from typing import Callable, Optional, Protocol, TextIO

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtt_terminal  # noqa: E402  (same folder)

BLOCK_SIZE = 64
BAUD = 115200
ANSWER_TIMEOUT_S = 2.0
ERASE_TIMEOUT_S = 8.0  # Datasheet: at most 2 s for a 128 KB sector, plus the metadata sector.
MAX_RETRIES = 5
RTT_CHUNK = 48         # The firmware buffer holds 63 bytes.
RTT_GAP_S = 0.012
MODES = ("", "badcrc", "missing", "half", "force")


class Link(Protocol):
    """A byte stream to the kit."""

    def read(self) -> bytes: ...
    def write(self, data: bytes) -> None: ...
    def close(self) -> None: ...


class SerialLink:
    """USB-UART adapter (needs pyserial)."""

    def __init__(self, port: str) -> None:
        import serial  # Only needed here.

        self._port = serial.Serial(port, BAUD, timeout=0.05)

    def read(self) -> bytes:
        return self._port.read(self._port.in_waiting or 1)

    def write(self, data: bytes) -> None:
        self._port.write(data)

    def close(self) -> None:
        self._port.close()


class RttLink:
    """The terminal of the firmware in RAM, read by OpenOCD through the ST-Link."""

    def __init__(self, cubeide: Path) -> None:
        program, scripts = rtt_terminal.find_openocd(cubeide)
        self._openocd = rtt_terminal.OpenOcd(rtt_terminal.openocd_command(program, scripts))
        try:
            self._openocd.wait_until_ready()
            self._socket = rtt_terminal.connect()
        except (RuntimeError, OSError):
            self._openocd.stop()
            raise
        self._socket.settimeout(0.05)

    def read(self) -> bytes:
        try:
            data = self._socket.recv(4096)
        except TimeoutError:
            return b""
        if not data:
            raise OSError("OpenOCD closed the connection")
        return data

    def write(self, data: bytes) -> None:
        for i in range(0, len(data), RTT_CHUNK):
            self._socket.sendall(data[i:i + RTT_CHUNK])
            time.sleep(RTT_GAP_S)

    def close(self) -> None:
        self._socket.close()
        self._openocd.stop()


class SimLink:
    """The simulator of Tests/simulator.c, to try the commands without the kit."""

    def __init__(self, program: Path) -> None:
        self._process = subprocess.Popen([str(program)], stdin=subprocess.PIPE,
                                         stdout=subprocess.PIPE, bufsize=0)

    def read(self) -> bytes:
        assert self._process.stdout is not None
        data = self._process.stdout.read(4096)
        if not data:
            raise OSError("simulator stopped")
        return data

    def write(self, data: bytes) -> None:
        assert self._process.stdin is not None
        self._process.stdin.write(data)

    def close(self) -> None:
        self._process.kill()
        self._process.wait()
        for pipe in (self._process.stdin, self._process.stdout):
            if pipe is not None:
                pipe.close()


class Device:
    """Splits the log of the kit into lines and finds the answers in it."""

    def __init__(self, link: Link, log: TextIO, show: Callable[[str], None] = print) -> None:
        self._link = link
        self._log = log
        self._show = show
        self._answers: "queue.Queue[str]" = queue.Queue()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._receive, daemon=True)
        self._thread.start()

    @property
    def alive(self) -> bool:
        """False after the connection was lost."""
        return not self._stop.is_set()

    def _receive(self) -> None:
        pending = b""
        while not self._stop.is_set():
            try:
                pending += self._link.read()
            except (OSError, ValueError) as error:
                if not self._stop.is_set():
                    self._show(f"[client] connection lost: {error}")
                    self._stop.set()
                return
            *lines, pending = pending.split(b"\n")
            for raw in lines:
                line = raw.decode("ascii", errors="replace").rstrip("\r")
                self._log.write(line + "\n")
                self._log.flush()
                if "result=ACK next=" not in line or line.split("seq=")[1].split()[0].endswith("0"):
                    self._show(line)  # Every tenth accepted block is enough on the screen.
                self._answers.put(line)

    def note(self, text: str) -> None:
        """Write a headline to the log and the screen."""
        self._log.write(f"\n===== {text} =====\n")
        self._show(f"\n===== {text} =====")

    def send(self, line: str) -> None:
        """Send one command line."""
        self._link.write((line + "\r").encode("ascii", errors="replace"))

    def ask(self, line: str, pattern: str, timeout_s: float = ANSWER_TIMEOUT_S) -> re.Match[str]:
        """Send a command and wait for a log line that matches.

        Raises:
            TimeoutError: if none arrives in time.
        """
        while not self._answers.empty():
            self._answers.get_nowait()
        self.send(line)
        return self.wait_for(pattern, timeout_s)

    def wait_for(self, pattern: str, timeout_s: float) -> re.Match[str]:
        """Wait for a log line that matches."""
        deadline = time.monotonic() + timeout_s
        while (left := deadline - time.monotonic()) > 0 and self.alive:
            try:
                match = re.search(pattern, self._answers.get(timeout=min(left, 0.2)))
            except queue.Empty:
                continue
            if match:
                return match
        raise TimeoutError(f"no answer that matches '{pattern}' within {timeout_s} s")

    def close(self) -> None:
        """Stop the receiver and close the link."""
        self._stop.set()
        self._link.close()
        self._thread.join(timeout=2)


def choose_file(base: str, slot: str) -> Path:
    """images/app_v2 and slot B -> images/app_v2_B.img. A full file name is taken as it is."""
    path = Path(base)
    return path if path.suffix == ".img" else path.with_name(f"{path.name}_{slot}.img")


def send_block(device: Device, sequence: int, offset: int, block: bytes) -> None:
    """Send one block until it is stored; a lost answer is not an error.

    Raises:
        RuntimeError: if the kit refuses the block for good.
    """
    pattern = rf"DATA seq={sequence} .*result=(ACK|NACK)(?: reason=(\w+) expected_seq=(\d+))?"
    for _ in range(MAX_RETRIES):
        try:
            answer = device.ask(f"DATA {sequence} {offset} {block.hex().upper()}", pattern)
        except TimeoutError:
            continue
        if answer[1] == "ACK" or (answer[2] == "SEQUENCE" and int(answer[3]) == sequence + 1):
            return  # Stored now, or stored before and only the answer was lost.
        raise RuntimeError(f"block {sequence} refused: {answer[2]}")
    raise RuntimeError(f"block {sequence}: no answer after {MAX_RETRIES} attempts")


def send_image(device: Device, base: str, mode: str = "") -> bool:
    """BEGIN, all DATA blocks, END. Returns True if the kit accepted the image.

    Raises:
        OSError, RuntimeError, TimeoutError: if the file or the transfer is not usable.
    """
    if mode not in MODES:
        raise RuntimeError(f"unknown mode '{mode}', use one of {MODES[1:]}")
    target = device.ask("INFO", r"\[INFO\].* target=([AB-])")[1]
    if target == "-":
        raise RuntimeError("no free slot: CONFIRM the running image first")
    path = choose_file(base, target)
    image = path.read_bytes()
    version = int.from_bytes(image[16:20], "little")  # fw_version in the header.
    begin = f"BEGIN {version} {len(image)} {zlib.crc32(image):08X}" + " FORCE" * (mode == "force")
    if device.ask(begin, r"BEGIN .*result=(ACCEPT|REJECT)", ERASE_TIMEOUT_S)[1] != "ACCEPT":
        return False

    sent = bytearray(image)
    if mode == "badcrc":
        sent[len(sent) // 2] ^= 0x01
    blocks = range(0, len(sent), BLOCK_SIZE)
    if mode == "missing":
        blocks = blocks[:-1]
    elif mode == "half":
        blocks = blocks[:len(blocks) // 2]
    start = time.monotonic()
    for sequence, offset in enumerate(blocks):
        send_block(device, sequence, offset, bytes(sent[offset:offset + BLOCK_SIZE]))
    print(f"[client] {path.name}: {len(blocks)} blocks in {time.monotonic() - start:.1f} s")
    if mode == "half":
        print("[client] stopped in the middle; press RESET on the kit, or wait for the time-out")
        return False
    return device.ask("END", r"END .*result=(ACCEPT|REJECT)", ERASE_TIMEOUT_S)[1] == "ACCEPT"


def run_script(device: Device, path: str) -> bool:
    """Execute every line of a file. Returns False if it contains :quit."""
    try:
        lines = Path(path).read_text(encoding="utf-8").splitlines()
    except OSError as error:
        print(f"[client] {error}")
        return True
    return all(run_command(device, line) for line in lines)


def run_command(device: Device, line: str) -> bool:
    """Execute one line typed by the user. Returns False on :quit."""
    words = line.split()
    if not words or words[0].startswith("#"):
        return True
    if words[0] == ":run" and len(words) == 2:
        return run_script(device, words[1])
    if words[0] == ":note":
        device.note(" ".join(words[1:]))
        return True
    if words[0] == ":wait" and len(words) == 2 and re.fullmatch(r"\d+(\.\d+)?", words[1]):
        time.sleep(float(words[1]))
        return True
    if words[0] == ":quit":
        return False
    if words[0] == ":send" and len(words) in (2, 3):
        try:
            accepted = send_image(device, words[1], words[2] if len(words) == 3 else "")
            print("[client] image accepted, type RESET" if accepted else "[client] image not accepted")
        except (OSError, RuntimeError, TimeoutError) as error:
            print(f"[client] {error}")
    elif words[0].startswith(":"):
        print("[client] :send <image> [badcrc|missing|half|force], :run <file>, :wait <s>, "
              ":note <text>, :quit")
    else:
        device.send(line.strip())
    return True


def main(argv: Optional[list[str]] = None) -> int:
    """Open the link and run the terminal."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--port", help="serial port, e.g. COM5")
    group.add_argument("--rtt", action="store_true", help="use the ST-Link instead of a UART")
    group.add_argument("--sim", type=Path, help="simulator program, for tests")
    parser.add_argument("--cubeide", type=Path, default=Path(rtt_terminal.DEFAULT_CUBEIDE))
    parser.add_argument("--log", type=Path, default=Path("LOG_LAB05.txt"), help="appended")
    args = parser.parse_args(argv)
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")  # type: ignore[union-attr]

    try:
        link: Link = (SerialLink(args.port) if args.port
                      else SimLink(args.sim) if args.sim else RttLink(args.cubeide))
    except (ImportError, OSError, RuntimeError) as error:
        print(f"[client] cannot connect: {error}")
        return 1
    with args.log.open("a", encoding="utf-8") as log:
        log.write(f"\n===== session {datetime.datetime.now():%Y-%m-%d %H:%M:%S} =====\n")
        print(f"[client] connected, log: {args.log.resolve()}. :send <image>, :quit")
        device = Device(link, log)
        try:
            while device.alive and run_command(device, input()):
                pass
        except (KeyboardInterrupt, EOFError):
            pass
        finally:
            device.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())

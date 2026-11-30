"""Send the Lab 3 test commands over UART and save the complete log.

Usage (close every other program that uses the port first):

    python Tools/run_uart_tests.py --port COM18

The script waits for the [BOOT] line, so press RESET on the board after starting
it. If no [BOOT] line arrives in time it continues without one. The log is saved
to a new file in the project folder; existing files are never overwritten.
"""
from __future__ import annotations

import argparse
import sys
import time
from datetime import datetime
from pathlib import Path
from typing import TextIO

import serial

BAUD_RATE = 115200
READ_TIMEOUT_S = 0.1

# (command, seconds to keep logging afterwards). An empty command only waits.
Step = tuple[str, float]

STEPS: list[Step] = [
    ("", 65.0),  # T2: at least 60 s without any command.
    ("STATUS", 4.0),
    ("SET 0x12 0x34", 4.0),  # T1
    ("SET 0xFF 0x02", 4.0),  # T3: the sum exceeds 0xFF.
    ("SET 256 1", 3.0),  # T1: value out of range.
    ("SET 0x12", 3.0),  # T1: missing field.
    ("SET 0x12 0x34", 4.0),
    ("TEST CTR SKIP 3", 4.0),  # T4
    ("TEST CTR REPEAT", 4.0),
    ("TEST CTR LOSE 4", 4.0),
    ("TEST CTR LOSE 16", 4.0),
    ("TEST CRC ON", 6.0),  # T5
    ("TEST CRC OFF", 4.0),
    ("TEST ARB", 4.0),  # T7
    ("TEST ARB", 4.0),
    ("TEST ARB", 4.0),
    ("TEST HOLD", 4.0),  # T8
    ("TRACE ON", 5.0),
    ("TRACE OFF", 3.0),
    ("STATUS", 4.0),
]


class LineLogger:
    """Split the received bytes into lines and log each with a timestamp."""

    def __init__(self, port: serial.Serial, log: TextIO) -> None:
        self._port = port
        self._log = log
        self._buffer = b""

    def pump(self, seconds: float, stop_at: str | None = None) -> bool:
        """Log for a number of seconds; return True as soon as stop_at is seen."""
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            self._buffer += self._port.read(4096)
            while b"\n" in self._buffer:
                raw, self._buffer = self._buffer.split(b"\n", 1)
                text = raw.decode("ascii", "replace").rstrip("\r")
                self._write(text)
                if stop_at is not None and stop_at in text:
                    return True
        return False

    def send(self, command: str) -> None:
        """Send one command line and note it in the log."""
        self._write(f">>> {command}")
        self._port.write(command.encode("ascii") + b"\r")

    def _write(self, text: str) -> None:
        stamp = datetime.now().strftime("%H:%M:%S.%f")[:-3]
        self._log.write(f"[{stamp}] {text}\n")
        self._log.flush()


def parse_args() -> argparse.Namespace:
    """Read the command-line options."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", required=True, help="serial port, e.g. COM18")
    parser.add_argument("--wait-boot", type=float, default=120.0,
                        help="seconds to wait for RESET")
    parser.add_argument("--listen", type=float, default=0.0,
                        help="only log for this many seconds, send nothing")
    return parser.parse_args()


def main() -> int:
    """Run the steps; return a process exit code."""
    args = parse_args()
    project = Path(__file__).resolve().parent.parent
    path = project / f"uart_log_{datetime.now():%Y%m%d_%H%M%S}.txt"

    try:
        port = serial.Serial(args.port, BAUD_RATE, timeout=READ_TIMEOUT_S)
    except serial.SerialException as error:
        print(f"Cannot open {args.port}: {error}", file=sys.stderr)
        return 1

    with port, path.open("x", encoding="utf-8", newline="\n") as log:
        logger = LineLogger(port, log)
        print(f"Logging to {path.name}", flush=True)
        if args.listen > 0.0:
            logger.pump(args.listen)
        else:
            booted = logger.pump(args.wait_boot, stop_at="[BOOT]")
            print("BOOT seen" if booted else "no BOOT line, continuing", flush=True)
            for command, seconds in STEPS:
                if command:
                    logger.send(command)
                logger.pump(seconds)
    print("Done", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())

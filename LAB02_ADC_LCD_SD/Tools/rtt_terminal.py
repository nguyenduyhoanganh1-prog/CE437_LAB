"""Terminal for LAB02 over the ST-Link, for when no USB-UART adapter works.

The firmware copies every log line into a RAM ring buffer laid out like
SEGGER RTT (Core/Src/rtt_term.c) and reads commands from a second one.
OpenOCD, which ships with STM32CubeIDE, reads and writes that RAM through the
ST-Link while the CPU keeps running, and offers it on a local TCP port. This
script starts OpenOCD, shows the log, sends typed commands and appends
everything to a log file (older logs are never overwritten).

Usage (from the project folder, after flashing the firmware and closing any
debug session in CubeIDE):

    python Tools/rtt_terminal.py
    python Tools/rtt_terminal.py --log LOG_LAB02_T1_T8.txt

Type commands as on the UART (HELP, STATUS, PERF, ...). Ctrl+C quits.
"""

from __future__ import annotations

import argparse
import codecs
import collections
import datetime
import glob
import os
import queue
import socket
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import Optional, TextIO

DEFAULT_CUBEIDE = r"C:\STM32_tool\STM32CubeIDE_2.1.1\STM32CubeIDE"
RTT_PORT = 19021
RAM_START = 0x20000000
RAM_SIZE = 0x20000  # SRAM1 + SRAM2 of the STM32F405, where the control block lives.
POLL_MS = 10
START_TIMEOUT_S = 20.0
CONNECT_TIMEOUT_S = 5.0
RECEIVE_SIZE = 4096
MESSAGES_KEPT = 50
# The firmware command buffer holds 64 bytes and is not read while a request is
# on the bus, so pasted lines are sent one by one, in small pieces.
CHUNK_SIZE = 32
CHUNK_GAP_S = 0.02
LINE_GAP_S = 0.4  # Longer than one request incl. its 150 ms timeout.


def find_openocd(cubeide: Path) -> tuple[Path, Path]:
    """Return the OpenOCD program and the ST script folder of a CubeIDE install.

    Raises:
        FileNotFoundError: if either one is missing.
    """
    plugins = cubeide / "plugins"
    programs = sorted(glob.glob(str(plugins / "*externaltools.openocd.win32*" / "tools" / "bin" / "openocd.exe")))
    scripts = sorted(glob.glob(str(plugins / "*mcu.debug.openocd_*" / "resources" / "openocd" / "st_scripts")))
    if not programs or not scripts:
        raise FileNotFoundError(f"OpenOCD not found under {plugins}; pass --cubeide <STM32CubeIDE folder>")
    return Path(programs[-1]), Path(scripts[-1])


def openocd_command(program: Path, scripts: Path) -> list[str]:
    """Build the OpenOCD command line: attach without reset or halt, then serve RTT."""
    return [
        str(program),
        "-s", str(scripts),
        "-f", "interface/stlink-dap.cfg",
        "-c", "transport select dapdirect_swd",
        "-f", "target/stm32f4x.cfg",
        "-c", "gdb_port disabled",
        "-c", "tcl_port disabled",
        "-c", "telnet_port disabled",
        "-c", "init",
        "-c", f"rtt setup {RAM_START:#x} {RAM_SIZE:#x} {{SEGGER RTT}}",
        "-c", "rtt start",
        "-c", f"rtt polling_interval {POLL_MS}",
        "-c", f"rtt server start {RTT_PORT} 0",
    ]


class OpenOcd:
    """OpenOCD running in the background; collects its messages for diagnosis."""

    def __init__(self, command: list[str]) -> None:
        self.messages: collections.deque[str] = collections.deque(maxlen=MESSAGES_KEPT)
        self.ready = threading.Event()
        self.found = threading.Event()
        self.process = subprocess.Popen(
            command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace"
        )
        threading.Thread(target=self._collect, daemon=True).start()

    def _collect(self) -> None:
        assert self.process.stdout is not None
        for line in self.process.stdout:
            self.messages.append(line.rstrip())
            if "Control block found" in line:
                self.found.set()
            if f"Listening on port {RTT_PORT}" in line:
                self.ready.set()

    def wait_until_ready(self) -> None:
        """Wait for the RTT server.

        Raises:
            RuntimeError: with OpenOCD's last messages, if it stopped or took too long.
        """
        deadline = time.monotonic() + START_TIMEOUT_S
        while time.monotonic() < deadline:
            if self.ready.is_set():
                return
            if self.process.poll() is not None:
                break
            time.sleep(0.1)
        tail = "\n".join(self.messages)
        raise RuntimeError(f"OpenOCD did not start the RTT server.\n{tail}")

    def stop(self) -> None:
        """Stop OpenOCD; the target keeps running."""
        if self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.process.kill()


def receive_forever(link: socket.socket, log: TextIO, stop: threading.Event) -> None:
    """Copy everything the firmware sends to the screen and to the log file."""
    # Incremental, so a character split between two packets is not mangled.
    decoder = codecs.getincrementaldecoder("utf-8")(errors="replace")
    while not stop.is_set():
        try:
            data = link.recv(RECEIVE_SIZE)
            if not data:
                break
            text = decoder.decode(data)
            sys.stdout.write(text.replace("\r\n", "\n"))
            sys.stdout.flush()
            log.write(text)
            log.flush()
        except (OSError, ValueError) as error:  # UnicodeError is a ValueError.
            if not stop.is_set():  # Closing the socket on exit is not an error.
                print(f"\n[rtt_terminal] receive error: {error}")
            break
    if not stop.is_set():
        print("\n[rtt_terminal] connection to OpenOCD closed; press Enter to quit.")
    stop.set()


def connect() -> socket.socket:
    """Open the RTT TCP port of OpenOCD."""
    deadline = time.monotonic() + CONNECT_TIMEOUT_S
    while True:
        try:
            return socket.create_connection(("127.0.0.1", RTT_PORT), timeout=1.0)
        except OSError:
            if time.monotonic() > deadline:
                raise
            time.sleep(0.2)


def chunks(line: str, size: int = CHUNK_SIZE) -> list[bytes]:
    """Split one command line, CR included, into pieces the firmware buffer can take."""
    data = (line + "\r").encode("ascii", errors="replace")
    return [data[i:i + size] for i in range(0, len(data), size)]


def send_forever(link: socket.socket, lines: "queue.Queue[Optional[str]]",
                 stop: threading.Event) -> None:
    """Send queued lines with pauses, so a pasted block is not lost."""
    while not stop.is_set():
        line = lines.get()
        if line is None:
            break
        try:
            for piece in chunks(line):
                link.sendall(piece)
                time.sleep(CHUNK_GAP_S)
        except OSError as error:
            if not stop.is_set():
                print(f"\n[rtt_terminal] send error: {error}")
            stop.set()
            break
        time.sleep(LINE_GAP_S)


def relay(link: socket.socket, log_path: Path) -> None:
    """Relay between the keyboard, the firmware and the log file until Ctrl+C."""
    stop = threading.Event()
    with log_path.open("a", encoding="utf-8", newline="") as log:
        stamp = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
        log.write(f"\r\n===== RTT session {stamp} =====\r\n")
        print(f"[rtt_terminal] connected, logging to {log_path.resolve()}. Ctrl+C quits.")
        lines: "queue.Queue[Optional[str]]" = queue.Queue()
        threading.Thread(target=receive_forever, args=(link, log, stop), daemon=True).start()
        threading.Thread(target=send_forever, args=(link, lines, stop), daemon=True).start()
        try:
            while not stop.is_set():
                line = input()
                if stop.is_set():
                    break
                lines.put(line)
        finally:
            stop.set()
            lines.put(None)


def run(cubeide: Path, log_path: Path) -> int:
    """Start OpenOCD, relay, and always stop OpenOCD again so the ST-Link is freed."""
    program, scripts = find_openocd(cubeide)
    openocd = OpenOcd(openocd_command(program, scripts))
    link: Optional[socket.socket] = None
    try:
        openocd.wait_until_ready()
        if not openocd.found.is_set():
            print("[rtt_terminal] WARNING: RTT control block not reported yet; "
                  "is the new firmware flashed?")
        link = connect()
        link.settimeout(None)
        relay(link, log_path)
    except (KeyboardInterrupt, EOFError):
        pass
    except (RuntimeError, OSError) as error:
        print(f"[rtt_terminal] {error}")
        return 1
    finally:
        if link is not None:
            link.close()
        openocd.stop()
    print("\n[rtt_terminal] stopped; the board keeps running.")
    return 0


def main(argv: Optional[list[str]] = None) -> int:
    """Parse the arguments and run the terminal."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cubeide", type=Path, default=Path(os.environ.get("STM32CUBEIDE", DEFAULT_CUBEIDE)),
                        help="STM32CubeIDE folder that contains 'plugins'")
    parser.add_argument("--log", type=Path, default=Path("LOG_LAB02_RTT.txt"),
                        help="log file; new sessions are appended")
    args = parser.parse_args(argv)
    # The Windows console may not be UTF-8; never let one odd character stop the log.
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")  # type: ignore[union-attr]
    return run(args.cubeide, args.log)


if __name__ == "__main__":
    sys.exit(main())

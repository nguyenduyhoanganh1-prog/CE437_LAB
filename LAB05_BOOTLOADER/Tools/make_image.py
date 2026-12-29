"""Build update images (header + program) for Lab 5 from the ELF files of LAB05_APP.

    python Tools/make_image.py --version 2
    python Tools/make_image.py --version 3 --selftest-fail
    python Tools/make_image.py --version 4 --bad-signature

One image is made per slot, because a program is linked for one address:
images/app_v2_A.img and images/app_v2_B.img. The layout is fw_image_header_t in
Common/Inc/fw_image.h. The "signature" is a fixed text for the stub of the lab.
"""
from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path
from typing import Optional

ROOT = Path(__file__).resolve().parent.parent
HEADER_SIZE = 0x200
SLOT_SIZE = 0x20000
SLOT_ADDRESS = {"A": 0x08020000, "B": 0x08040000}
MAGIC = 0x35424C46
HEADER_VERSION = 1
SIGNATURE = b"CE437-LAB5-DEMO".ljust(16, b"\0")
FLAG_SELFTEST_FAIL = 1
FLAG_HANG = 2
MIN_PAYLOAD = 0x200
PT_LOAD, SHT_NOBITS, SHF_ALLOC = 1, 8, 2


def read_elf(path: Path) -> tuple[int, bytes]:
    """Return load address and content of the program in a 32-bit ARM ELF file.

    Works on sections: a segment may also contain the ELF headers, which the linker
    puts in front of the vector table to align the file.

    Raises:
        ValueError: if it is not such a file.
    """
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x01\x01" or struct.unpack_from("<H", data, 18)[0] != 40:
        raise ValueError(f"{path} is not a 32-bit little-endian ARM ELF file")
    segment_table, section_table = struct.unpack_from("<II", data, 28)
    segment_size, segment_count, section_size, section_count = struct.unpack_from("<4H", data, 42)
    segments = [struct.unpack_from("<5I", data, segment_table + i * segment_size)
                for i in range(segment_count)]
    parts = []
    for i in range(section_count):
        _, kind, flags, _, offset, size = struct.unpack_from("<6I", data,
                                                            section_table + i * section_size)
        if kind == SHT_NOBITS or not flags & SHF_ALLOC or size == 0:
            continue
        for segment_kind, start, _, load_address, length in segments:
            if segment_kind == PT_LOAD and start <= offset < start + length:
                parts.append((load_address + offset - start, data[offset:offset + size]))
                break
    if not parts:
        raise ValueError(f"{path} has nothing to load")
    start = min(address for address, _ in parts)
    program = bytearray(b"\xff" * (max(a + len(c) for a, c in parts) - start))
    for address, content in parts:
        program[address - start:address - start + len(content)] = content
    return start, bytes(program)


def build_image(slot: str, start: int, program: bytes, version: int, flags: int = 0,
                signature: bytes = SIGNATURE) -> bytes:
    """Put the header in front of a program.

    Raises:
        ValueError: if the program was linked for another place or does not fit.
    """
    base = SLOT_ADDRESS[slot]
    if start != base + HEADER_SIZE:
        raise ValueError(f"program starts at {start:#010x}, slot {slot} needs {base + HEADER_SIZE:#010x}")
    payload = program.ljust((len(program) + 3) // 4 * 4, b"\xff")
    if not MIN_PAYLOAD <= len(payload) <= SLOT_SIZE - HEADER_SIZE:
        raise ValueError(f"program size {len(payload)} does not fit in the slot")
    if not 0 < version < 2 ** 32:
        raise ValueError("version must be a positive 32-bit number")
    fields = struct.pack("<HH5I16s", HEADER_VERSION, HEADER_SIZE, base, version,
                         len(payload), zlib.crc32(payload), flags, signature)
    header = struct.pack("<II", MAGIC, zlib.crc32(fields)) + fields
    return header.ljust(HEADER_SIZE, b"\xff") + payload


def main(argv: Optional[list[str]] = None) -> int:
    """Parse the arguments and write one image per slot."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--version", type=int, required=True)
    parser.add_argument("--selftest-fail", action="store_true", help="demo: the self-test will fail")
    parser.add_argument("--hang", action="store_true", help="demo: the program stops at once")
    parser.add_argument("--bad-signature", action="store_true", help="demo: the stub will reject it")
    parser.add_argument("--app", type=Path, default=ROOT / "LAB05_APP", help="application project")
    parser.add_argument("--out", type=Path, default=ROOT / "images", help="output folder")
    args = parser.parse_args(argv)

    flags = FLAG_SELFTEST_FAIL * args.selftest_fail + FLAG_HANG * args.hang
    signature = b"WRONG".ljust(16, b"\0") if args.bad_signature else SIGNATURE
    suffix = "_fail" * args.selftest_fail + "_hang" * args.hang + "_badsig" * args.bad_signature
    try:
        args.out.mkdir(parents=True, exist_ok=True)
        for slot in SLOT_ADDRESS:
            elf = args.app / f"Slot{slot}" / "LAB05_APP.elf"
            image = build_image(slot, *read_elf(elf), args.version, flags, signature)
            target = args.out / f"app_v{args.version}{suffix}_{slot}.img"
            target.write_bytes(image)
            print(f"{target}  {len(image)} bytes  crc32=0x{zlib.crc32(image):08X}")
    except (OSError, ValueError) as error:
        print(f"[make_image] {error}\nBuild LAB05_APP in both configurations, SlotA and SlotB, first.")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

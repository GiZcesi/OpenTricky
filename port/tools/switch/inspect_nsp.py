#!/usr/bin/env python3
"""Structurally inspect a homebrew NSP/PFS0 and list its NCAs.

Does not decrypt anything: it only parses the PFS0 table and the NCA header
magic where readable. For a real verification use hactool/nut with prod.keys.
"""
import struct
import sys
from pathlib import Path


def pfs0_entries(data: bytes):
    magic, count, string_table_size = struct.unpack_from("<4sII", data, 0)
    if magic != b"PFS0":
        raise SystemExit(f"not a PFS0/NSP: magic={magic!r}")
    entry_table = 0x10
    strings = entry_table + count * 0x18
    out = []
    for i in range(count):
        off, size, name_off, _res = struct.unpack_from("<QQII", data, entry_table + i * 0x18)
        end = data.index(b"\0", strings + name_off)
        name = data[strings + name_off:end].decode("utf-8", "replace")
        out.append((name, off, size))
    return out


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(f"usage: {sys.argv[0]} <file.nsp>")
    path = Path(sys.argv[1])
    data = path.read_bytes()[: 0x10 + 0x18 * 64 + 0x1000]
    entries = pfs0_entries(data)
    print(f"{path} ({path.stat().st_size} bytes), {len(entries)} PFS0 entries")
    for name, off, size in entries:
        print(f"  {name:48s} off=0x{off:08x} size={size}")
    if not any(n.endswith(".nca") for n, _, _ in entries):
        raise SystemExit("no .nca entries: not an installable NSP")
    if not any(".cnmt.nca" in n for n, _, _ in entries):
        raise SystemExit("no cnmt NCA: installer will reject it")
    if not any(n.endswith(".tik") for n, _, _ in entries):
        print("note: no ticket (.tik) - installers must create a fake ticket")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Pack a converted PSP package's sharded PTX1 textures into one tex.pak.

Usage:
  python3 tools/convert/pack_textures.py out/guard128            # writes out/guard128/tex.pak
  python3 tools/convert/pack_textures.py /path/data --output /tmp/tex.pak

Format (little-endian, shared with source/platform/psp_texture_pack.hpp):
  header 16 bytes: magic "MWPK", u32 version=1, u32 entryCount, u32 reserved=0
  entryCount records, sorted by u64 hash (16 bytes): u64 FNV-1a(name), u32 absolute offset, u32 file bytes
  payloads: complete PTX1 files, each aligned to 16 bytes
`name` is the file's basename including `.ptx`, which is exactly the cell/actor texture name looked up by the runtime.
The runtime uses tex.pak when present and falls back to the individual sharded tex/<shard>/<name>.ptx files.
"""
import argparse
import struct
import sys
from pathlib import Path

MAGIC = b"MWPK"
VERSION = 1
HEADER = 16
ENTRY = 16
ALIGN = 16
FNV_OFFSET = 1469598103934665603
FNV_PRIME = 1099511628211


def fnv1a64(data: bytes) -> int:
    h = FNV_OFFSET
    for b in data:
        h ^= b
        h = (h * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return h


def align16(n: int) -> int:
    return (n + ALIGN - 1) & ~(ALIGN - 1)


def build_pack(tex_root: Path) -> tuple[bytes, int, int]:
    files = sorted(tex_root.rglob("*.ptx"))
    records = []
    names = set()
    for path in files:
        name = path.name
        if name in names:
            raise ValueError(f"duplicate texture basename in package: {name}")
        names.add(name)
        data = path.read_bytes()
        if len(data) < HEADER or data[:4] != b"PTX1":
            raise ValueError(f"not a PTX1 file: {path}")
        records.append((fnv1a64(name.encode("ascii")), name, data))
    records.sort(key=lambda r: r[0])
    for i in range(1, len(records)):
        if records[i - 1][0] == records[i][0]:
            raise ValueError(f"hash collision: {records[i - 1][1]} / {records[i][1]}")
    pos = align16(HEADER + ENTRY * len(records))
    table = []
    payloads = []
    for h, name, data in records:
        table.append(struct.pack("<QII", h, pos, len(data)))
        payloads.append((pos, data))
        pos = align16(pos + len(data))
    out = bytearray(pos)
    out[:HEADER] = struct.pack("<4sIII", MAGIC, VERSION, len(records), 0)
    at = HEADER
    for entry in table:
        out[at:at + ENTRY] = entry
        at += ENTRY
    for off, data in payloads:
        out[off:off + len(data)] = data
    return bytes(out), len(records), pos


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="converted PSP data directory (contains tex/ and manifest.json)")
    parser.add_argument("--output", type=Path, help="output file (default: <package>/tex.pak)")
    args = parser.parse_args()
    tex_root = args.package / "tex"
    if not tex_root.is_dir():
        print(f"no tex/ under {args.package}", file=sys.stderr)
        return 2
    out_path = args.output if args.output else args.package / "tex.pak"
    data, count, size = build_pack(tex_root)
    tmp = out_path.with_name(out_path.name + ".tmp")
    tmp.write_bytes(data)
    tmp.replace(out_path)
    print(f"tex.pak: {count} textures, {size // 1024} KB ({out_path})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

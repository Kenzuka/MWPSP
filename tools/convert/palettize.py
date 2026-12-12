"""Re-encode a converted PSP package's textures as 8-bit paletted PTX1.

Half the memory of the 16-bit formats at the same size, which is what an exterior needs: one Seyda Neen cell's
textures are 11 MB at 16 bits and two cells cannot fit on a PSP (docs/psp/RUNTIME_ISSUE_TRIAGE.md, R11).

    python3 tools/convert/palettize.py /path/to/data                  # every tex/**/*.ptx in place
    python3 tools/convert/palettize.py /path/to/data --cell cells/00/ext_m2_m10.cel --cell cells/03/ext_m2_m9.cel
    python3 tools/convert/palettize.py /path/to/data --dry-run

The package is derived data the user converted from their own game; this only rewrites those derived files, never the
original installation. Palettes are chosen per texture by median cut (tools/convert/psptexture.py).
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))

import psptexture  # noqa: E402

HEADER = psptexture.HEADER


def decode_ptx(path):
    """A PTX1 v3 texture as RGBA, for re-encoding (formats 1 and 2 are already 16-bit)."""
    data = Path(path).read_bytes()
    magic, version, fmt, _flags, width, height, stride, _reserved, payload = HEADER.unpack_from(data, 0)
    if magic != psptexture.MAGIC or version != psptexture.VERSION or len(data) != 20 + payload:
        raise ValueError(f"{path}: not a PTX1 v{psptexture.VERSION} file")
    if fmt == psptexture.FORMAT_INDEXED8:
        indices = np.frombuffer(data, dtype=np.uint8, count=stride * height, offset=20).reshape(height, stride)
        at = 20 + psptexture.palette_offset(stride, height)
        palette = np.frombuffer(data, dtype=np.uint8, count=psptexture.PALETTE_BYTES, offset=at).reshape(256, 4)
        rgba = palette[indices][:, :width]
        return Image.fromarray(rgba, "RGBA")
    raw = np.frombuffer(data, dtype="<u2", count=stride * height, offset=20)
    if fmt == psptexture.FORMAT_RGB565:
        r = ((raw & 0x1F) << 3).astype(np.uint8)
        g = (((raw >> 5) & 0x3F) << 2).astype(np.uint8)
        b = (((raw >> 11) & 0x1F) << 3).astype(np.uint8)
        a = np.full_like(r, 255)
    elif fmt == psptexture.FORMAT_RGBA4444:
        r = ((raw & 0xF) * 17).astype(np.uint8)
        g = (((raw >> 4) & 0xF) * 17).astype(np.uint8)
        b = (((raw >> 8) & 0xF) * 17).astype(np.uint8)
        a = (((raw >> 12) & 0xF) * 17).astype(np.uint8)
    else:
        raise ValueError(f"{path}: format {fmt} is not a 16-bit texture")
    rgba = np.stack([r, g, b, a], axis=1).reshape(height, stride, 4)[:, :width]
    return Image.fromarray(rgba, "RGBA")


def cel_texture_names(cell_path):
    """The texture names a converted cell references (the MWC1 header's table)."""
    raw = Path(cell_path).read_bytes()
    body = zlib.decompress(raw[8:]) if raw[:4] == b"MWZ1" else raw
    offset = 72
    count = struct.unpack_from("<I", body, offset)[0]
    offset += 4
    names = []
    for _ in range(count):
        names.append(body[offset:offset + 64].split(b"\0")[0].decode("ascii"))
        offset += 64
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="a converted MWPSP package (has tex/ and manifest.json)")
    parser.add_argument("--cell", action="append", default=[], help="only these cells' textures (path inside the package)")
    parser.add_argument("--limit", type=int, default=0, help="stop after this many textures (a quick check)")
    parser.add_argument("--dry-run", action="store_true", help="say what would change, write nothing")
    args = parser.parse_args()

    tex = args.package / "tex"
    if not tex.is_dir():
        print(f"no tex/ under {args.package}", file=sys.stderr)
        return 2
    wanted = None
    if args.cell:
        wanted = set()
        for cell in args.cell:
            wanted.update(cel_texture_names(args.package / cell))

    files = sorted(tex.rglob("*.ptx"))
    if wanted is not None:
        files = [p for p in files if p.name in wanted]
    if args.limit:
        files = files[: args.limit]

    before = after = 0
    changed = 0
    for path in files:
        try:
            image = decode_ptx(path)
            before += path.stat().st_size
            if args.dry_run:
                stride, height = image.size
                after += 20 + psptexture.palette_offset(*image.size) + psptexture.PALETTE_BYTES
                changed += 1
                continue
            result = psptexture.encode_indexed(image, path)
            after += result["bytes"]
            changed += 1
        except Exception as error:  # noqa: BLE001 - a bad file is reported, the rest still convert
            print(f"{path}: {error}", file=sys.stderr)
    print(f"{changed} textures: {before / 1048576:.1f} MB -> {after / 1048576:.1f} MB"
          + (" (dry run)" if args.dry_run else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())

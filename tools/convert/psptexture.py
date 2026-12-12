"""Encode a single image into the versioned, direct-color PSP texture format.

This module is deliberately separate from tex3ds/T3X encoding. The cell and
particle conversion pipeline uses it for the PSP profile; UI and other asset
pipelines still need profile wiring. Pixel rows are uncompressed and stored in
little-endian PSP GE format.
"""
import argparse
import struct
from pathlib import Path

from PIL import Image


MAGIC = b"PTX1"
VERSION = 3
FORMAT_RGB565 = 1
FORMAT_RGBA4444 = 2
HEADER = struct.Struct("<4sHBBHHHHI")
MAX_SIDE = 512


def _pack_rgb565(rgba):
    pixels = rgba.reshape(-1, 4).astype("uint16")
    # PSP GU_PSM_5650 stores red in bits 0..4 and blue in bits 11..15.
    packed = (pixels[:, 0] >> 3) | ((pixels[:, 1] >> 2) << 5) | ((pixels[:, 2] >> 3) << 11)
    return packed.astype("<u2", copy=False).tobytes()


def _pack_rgba4444(rgba):
    pixels = rgba.reshape(-1, 4).astype("uint16")
    # PSP GE GU_PSM_4444 stores ABGR nibbles (R in bits 0..3, A in 12..15).
    packed = ((pixels[:, 3] >> 4) << 12) | ((pixels[:, 2] >> 4) << 8) | ((pixels[:, 1] >> 4) << 4) | (pixels[:, 0] >> 4)
    return packed.astype("<u2", copy=False).tobytes()


def encode(image, output, alpha=True):
    """Write PTX1 with PSP GE ABGR4444 when alpha is needed, otherwise RGB565.

    The input must already have power-of-two dimensions. Resizing and UV
    correction are profile decisions made by the caller, not hidden here.
    """
    image = image.convert("RGBA")
    width, height = image.size
    if not (0 < width <= MAX_SIDE and 0 < height <= MAX_SIDE):
        raise ValueError(f"PSP texture dimensions exceed 1..{MAX_SIDE}: {width}x{height}")
    if width & (width - 1) or height & (height - 1):
        raise ValueError(f"PSP texture dimensions must be powers of two: {width}x{height}")

    import numpy as np

    rgba = np.asarray(image, dtype=np.uint8)
    has_alpha = alpha and bool((rgba[..., 3] != 255).any())
    fmt = FORMAT_RGBA4444 if has_alpha else FORMAT_RGB565
    payload = _pack_rgba4444(rgba) if has_alpha else _pack_rgb565(rgba)
    stride = width
    header = HEADER.pack(MAGIC, VERSION, fmt, 0, width, height, stride, 0, len(payload))
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(header + payload)
    return {"width": width, "height": height, "stride": stride, "format": fmt,
            "alpha": has_alpha, "bytes": len(header) + len(payload)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--opaque", action="store_true", help="encode as RGB565")
    args = parser.parse_args()
    result = encode(Image.open(args.input), args.output, alpha=not args.opaque)
    print(f"PTX1 {result['width']}x{result['height']} format={result['format']} bytes={result['bytes']}")


if __name__ == "__main__":
    main()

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
# 8-bit indices then a 256-entry RGBA8888 palette (R in the low byte, as the GE's GU_PSM_8888 CLUT wants it)
FORMAT_INDEXED8 = 3
PALETTE_BYTES = 256 * 4
HEADER = struct.Struct("<4sHBBHHHHI")
MAX_SIDE = 512


def palette_offset(stride, height):
    """Where an indexed texture's palette starts: the indices, then the palette on a 16-byte boundary."""
    return (stride * height + 15) & ~15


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


def pack_indexed8(rgba, width, height):
    """Quantise to at most 256 colours: 8-bit indices and a 256-entry RGBA8888 palette.

    Half the memory of the 16-bit formats at the same size, which is what an exterior needs (one Seyda Neen cell's
    textures are 11 MB at 16 bits and two cells cannot fit on a PSP). Colours are chosen by median cut on the pixels
    that are actually there; a texture with 256 or fewer distinct colours keeps them exactly. Pixels below half alpha
    go to the last palette entry, which is fully transparent.
    """
    import numpy as np

    pixels = rgba.reshape(-1, 4).astype(np.uint8)
    alpha = pixels[:, 3]
    transparent = alpha < 128
    colours = pixels[~transparent][:, :3] if transparent.any() else pixels[:, :3]
    if not len(colours):
        colours = pixels[:, :3]
    distinct = np.unique(colours, axis=0)
    limit = 255 if transparent.any() else 256
    if len(distinct) <= limit:
        palette = distinct.astype(np.uint8)
    else:
        # Median cut: split the box with the widest channel at its median until there are `limit` boxes
        boxes = [colours]
        while len(boxes) < limit:
            widest, spread, channel = -1, -1, 0
            for i, box in enumerate(boxes):
                if len(box) < 2:
                    continue
                channel_spread = (box.max(axis=0) - box.min(axis=0)).astype("int64")
                j = int(channel_spread.argmax())
                if channel_spread[j] > spread:
                    widest, spread, channel = i, int(channel_spread[j]), j
            if widest < 0:
                break
            box = boxes.pop(widest)
            middle = len(box) // 2
            # (a partition, not a sort: 256 splits of a full texture stay fast)
            values = box[:, channel]
            pivot = np.partition(values, middle)[middle]
            left = box[values <= pivot]
            right = box[values > pivot]
            if not len(left) or not len(right):
                boxes.append(box)
                break
            boxes.append(left)
            boxes.append(right)
        palette = np.array([box.mean(axis=0).round().astype(np.uint8) for box in boxes], dtype=np.uint8)
    entries = np.zeros((256, 4), dtype=np.uint8)
    entries[: len(palette), :3] = palette
    entries[: len(palette), 3] = 255
    if transparent.any():
        entries[255] = (0, 0, 0, 0)
        if len(palette) > 255:
            palette = palette[:255]
    # Every pixel takes the nearest palette entry, through a 5-bit-per-channel lookup built once (32^3 entries)
    used = entries[: max(1, len(palette)), :3].astype("int32")
    lut = np.zeros(32768, dtype=np.uint8)
    quantised = np.zeros((32768, 3), dtype="int32")
    order = np.arange(32768)
    quantised[:, 0] = (order & 31) << 3
    quantised[:, 1] = ((order >> 5) & 31) << 3
    quantised[:, 2] = ((order >> 10) & 31) << 3
    for start in range(0, 32768, 2048):
        c = quantised[start:start + 2048]
        d = ((c[:, None, :] - used[None, :, :]) ** 2).sum(axis=2)
        lut[start:start + len(c)] = d.argmin(axis=1)
    flat = pixels[:, :3].astype("int32")
    key = (flat[:, 0] >> 3) | ((flat[:, 1] >> 3) << 5) | ((flat[:, 2] >> 3) << 10)
    indices = lut[key]
    if transparent.any():
        indices[transparent] = 255
    indices = indices.reshape(height, width).astype(np.uint8)
    return indices.tobytes(), entries.tobytes()


def encode_indexed(image, output):
    """Write PTX1 with 8-bit indices and a palette (tools/convert/palettize.py re-encodes a package's textures)."""
    image = image.convert("RGBA")
    width, height = image.size
    if not (0 < width <= MAX_SIDE and 0 < height <= MAX_SIDE):
        raise ValueError(f"PSP texture dimensions exceed 1..{MAX_SIDE}: {width}x{height}")
    if width & (width - 1) or height & (height - 1):
        raise ValueError(f"PSP texture dimensions must be powers of two: {width}x{height}")

    import numpy as np

    rgba = np.asarray(image, dtype=np.uint8)
    indices, entries = pack_indexed8(rgba, width, height)
    stride = width
    padding = bytes(palette_offset(stride, height) - len(indices))
    payload = indices + padding + entries
    header = HEADER.pack(MAGIC, VERSION, FORMAT_INDEXED8, 0, width, height, stride, 0, len(payload))
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(header + payload)
    return {"width": width, "height": height, "stride": stride, "format": FORMAT_INDEXED8,
            "alpha": bool((rgba[..., 3] != 255).any()), "bytes": len(header) + len(payload)}


def encode_alpha8(image, output):
    """Write PTX1 with 8-bit indices used as alpha (white glyphs, A8 in the GE's T8 format).

    A font is a 256x256 alpha sheet. Direct RGBA4444 would cost 128 KB and lose alpha levels; indexed T8
    costs 64 KB and keeps all 256. Palette entry i is white with alpha i, so the renderer tints the glyphs.
    """
    import numpy as np

    image = image.convert("L")
    width, height = image.size
    if not (0 < width <= MAX_SIDE and 0 < height <= MAX_SIDE):
        raise ValueError(f"PSP texture dimensions exceed 1..{MAX_SIDE}: {width}x{height}")
    if width & (width - 1) or height & (height - 1):
        raise ValueError(f"PSP texture dimensions must be powers of two: {width}x{height}")

    indices = np.asarray(image, dtype=np.uint8).tobytes()
    stride = width
    entries = bytearray(256 * 4)
    for i in range(256):
        entries[i * 4 + 0] = 255
        entries[i * 4 + 1] = 255
        entries[i * 4 + 2] = 255
        entries[i * 4 + 3] = i
    padding = bytes(palette_offset(stride, height) - len(indices))
    payload = indices + padding + bytes(entries)
    header = HEADER.pack(MAGIC, VERSION, FORMAT_INDEXED8, 0, width, height, stride, 0, len(payload))
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(header + payload)
    return {"width": width, "height": height, "stride": stride, "format": FORMAT_INDEXED8,
            "alpha": True, "bytes": len(header) + len(payload)}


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

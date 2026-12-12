"""Encode Morrowind's animated water frames as PTX1 for the PSP package.

The 3DS animates the sea by cycling art/water/waterNN.t3x at Morrowind.ini [Water] SurfaceFPS; the PSP profile skipped
art/ entirely, so the sea was one static ripple texture slid over the surface (docs/psp/STATUS.md). This writes the same
frames as PTX1 into <package>/art/water/waterNN.ptx, which the PSP renderer cycles in their place.

    MW3DS_OUT=/path/to/package python tools/convert/waterframes.py

Reads the user's own installation (MW3DS_MORROWIND_DIR or .env), never the converted package's textures: the frames come
from textures\\water\\<SurfaceTexture>NN.dds in Morrowind.bsa, as the 3DS conversion takes them.
"""
import io
import os
import re
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "convert"))

from mwfiles import BSA, game_path  # noqa: E402
import psptexture  # noqa: E402


def env_value(name, default=""):
    value = os.environ.get(name)
    if value:
        return value
    try:
        for line in (ROOT / ".env").read_text(encoding="utf-8").splitlines():
            key, _, val = line.partition("=")
            if key.strip() == name:
                return val.strip().strip('"').strip("'")
    except OSError:
        pass
    return default


def water_ini(path):
    """Morrowind.ini's [Water] section, as the converter reads it."""
    values = {}
    try:
        text = path.read_text(encoding="latin-1", errors="replace")
    except OSError:
        return values
    part = re.search(r"^\[Water\](.*?)(?=^\[|\Z)", text, re.M | re.S)
    for line in (part.group(1).splitlines() if part else []):
        key, eq, value = line.partition("=")
        if eq and not key.strip().startswith(";"):
            values[key.strip().lower()] = value.strip()
    return values


def main():
    out = env_value("MW3DS_OUT")
    if not out:
        print("MW3DS_OUT is not set: point it at the converted package", file=sys.stderr)
        return 2
    package = Path(out)
    install = Path(env_value("MW3DS_MORROWIND_DIR"))
    if not install.is_dir():
        print(f"MW3DS_MORROWIND_DIR is not a directory: {install}", file=sys.stderr)
        return 2
    data_files = install / "Data Files"
    archive_path = game_path(data_files, "Morrowind.bsa")
    if not Path(archive_path).is_file():
        print(f"no Morrowind.bsa under {data_files}", file=sys.stderr)
        return 2
    archive = BSA(archive_path)
    ini = water_ini(game_path(install, "Morrowind.ini"))
    stem = ini.get("surfacetexture", "water")
    count = int(float(ini.get("surfaceframecount", 32) or 32))
    # (64 rather than Morrowind's 128: 32 frames of 64x64 paletted come to 164 KB, which the PSP can hold beside a cell;
    # 128x128 is 544 KB and the heap after a cell has 48. The ripples are a low-frequency pattern and still read.)
    size = int(os.environ.get("MW3DS_WATER_SIZE") or 64)
    # (fewer frames of the sequence, evenly spaced: 16 of 64x64 paletted come to 82 KB, which a cell's memory can spare;
    # the renderer plays them slower so the ripples keep the game's own 2.7 s loop)
    count = min(count, 64)
    frames_wanted = int(os.environ.get("MW3DS_WATER_FRAMES") or 16)
    picked = [round(k * (count - 1) / max(1, frames_wanted - 1)) for k in range(min(count, frames_wanted))] if count > 1 else [0]
    written = 0
    for i in picked:
        try:
            raw = archive.read(rf"textures\water\{stem}{i:02d}.dds")
        except KeyError:
            break
        image = Image.open(io.BytesIO(raw)).convert("RGB")
        image = image.resize((size, size), Image.LANCZOS)
        # (paletted: 32 frames of a smooth ripple keep their look at 256 colours, and the PSP has 17 KB a frame
        # for them instead of 33)
        psptexture.encode_indexed(image, package / "art" / "water" / f"water{written:02d}.ptx")
        written += 1
    if not written:
        print("no water frames found in the archive", file=sys.stderr)
        return 1
    print(f"{written} of {count} water frames ({size}x{size}) -> {package / 'art' / 'water'}"
          f", SurfaceFPS {ini.get('surfacefps', 12)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

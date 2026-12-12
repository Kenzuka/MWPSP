"""Encode Morrowind's animated water frames as PTX1 for the PSP package.

The 3DS animates the sea by cycling art/water/waterNN.t3x at Morrowind.ini [Water] SurfaceFPS; the PSP profile skipped
art/ entirely, so the sea was one static ripple texture slid over the surface (docs/psp/STATUS.md). This writes the same
frames as PTX1 into <package>/art/water/waterNN.ptx, which the PSP renderer cycles in their place.

    MW3DS_OUT=/path/to/package python tools/convert/waterframes.py

Reads the user's own installation (MW3DS_MORROWIND_DIR or .env), never the converted package's textures: the frames come
from textures\\water\\<SurfaceTexture>NN.dds in Morrowind.bsa, as the 3DS conversion takes them.
"""
import io
import math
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


def write_water_frames(archive, ini, package):
    """Write the PSP subset of the source loop and return (exported, source count, source FPS)."""
    ini = {key.lower(): value.partition(";")[0].strip() for key, value in ini.items()}

    def positive_number(key, default):
        try:
            number = float(ini.get(key, default))
        except ValueError:
            return default
        return number if number > 0 and math.isfinite(number) else default

    stem = ini.get("surfacetexture") or "water"
    count = max(1, min(64, int(positive_number("surfaceframecount", 32))))
    fps = positive_number("surfacefps", 12)
    size = int(os.environ.get("MW3DS_WATER_SIZE") or 64)
    wanted = min(count, int(os.environ.get("MW3DS_WATER_FRAMES") or 8))
    if size < 1 or size > 512 or size & (size - 1) or wanted < 1:
        raise ValueError("water frame size must be a power of two up to 512 and frame count must be positive")
    directory = package / "art" / "water"
    written = 0
    for frame in range(wanted):
        source = frame * count // wanted      # sample the entire loop at equal intervals
        try:
            raw = archive.read(rf"textures\water\{stem}{source:02d}.dds")
        except KeyError:
            break
        with Image.open(io.BytesIO(raw)) as image:
            image = image.convert("RGB").resize((size, size), Image.LANCZOS)
        psptexture.encode_indexed(image, directory / f"water{written:02d}.ptx")
        written += 1
    # A previous export may have used a larger frame count.
    for path in directory.glob("water[0-9][0-9].ptx"):
        if int(path.stem[-2:]) >= written:
            path.unlink()
    return written, count, fps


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
    written, count, fps = write_water_frames(archive, water_ini(game_path(install, "Morrowind.ini")), package)
    if not written:
        print("no water frames found in the archive", file=sys.stderr)
        return 1
    print(f"{written} of {count} water frames -> {package / 'art' / 'water'}, SurfaceFPS {fps:g}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

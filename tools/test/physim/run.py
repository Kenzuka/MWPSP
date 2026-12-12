"""Builds tools/test/physim (the game's own player + collision code, host-compiled with zig or CXX) and runs it
against a converted cell stem or a direct .cel path:
python tools/test/physim/run.py balmora__ra_virr__trader -256 -64 93 [walks] [seconds]
python tools/test/physim/run.py /tmp/synthetic.cel 0 0 0 inspect"""
import os
import importlib.util
import shlex
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).parent
BUILD = ROOT / "build" / "physim"
# converted data to read (MW3DS_OUT=out/world for the whole island)
DATA = Path(os.environ.get("MW3DS_OUT") or ROOT / "out" / "data")


def build():
    """physim.exe, rebuilt when its sources changed."""
    BUILD.mkdir(parents=True, exist_ok=True)
    exe = BUILD / "physim.exe"
    src = ROOT / "source"
    srcs = [HERE / "physim.cpp", src / "mwphysics" / "playerphysics.cpp", src / "mwphysics" / "physicssystem.cpp",
            src / "platform" / "cellarena.cpp", src / "platform" / "memstat.cpp",
            src / "platform" / "console.cpp", src / "components" / "debug" / "profile.cpp",
            src / "mwworld" / "player.hpp", src / "mwphysics" / "physicssystem.hpp",
            src / "platform" / "cellarena.hpp", src / "platform" / "cellarena_sync.hpp",
            src / "platform" / "memstat.hpp", src / "platform" / "console.hpp",
            src / "components" / "debug" / "profile.hpp", HERE / "stub" / "3ds.h",
            ROOT / "tools" / "test" / "native" / "stub" / "citro3d.h",
            ROOT / "tools" / "test" / "native" / "stub" / "3ds.h"]
    if not exe.exists() or max(s.stat().st_mtime for s in srcs) > exe.stat().st_mtime:
        compiler = ([sys.executable, "-m", "ziglang", "c++"]
                    if importlib.util.find_spec("ziglang")
                    else shlex.split(os.environ.get("CXX", "g++")))
        subprocess.check_call([*compiler, "-O2", "-std=c++17", "-w",                                "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                               "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                               "-include", "cstring", "-include", "citro3d.h",
                               "-I", str(HERE / "stub"), "-I", str(ROOT / "tools" / "test" / "native" / "stub"),
                               "-I", str(src),
                               *(str(s) for s in srcs if s.suffix == ".cpp"), "-o", str(exe)])
    return exe


def cell_file(stem, ext, data=None):
    """A cell's file: cells/<xx>/<stem><ext> (level.py shard_cells), else the older cells/<stem><ext>."""
    import zlib as _z
    base = (data or DATA) / "cells"
    p = base / ("%02x" % (_z.crc32(stem.encode("latin-1")) & 63)) / (stem + ext)
    return p if p.exists() else base / (stem + ext)


def raw_cell(stem):
    """The cell file uncompressed, where physim can read it."""
    source = Path(stem)
    if not source.is_file():
        source = cell_file(stem, ".cel")
    data = source.read_bytes()
    if data[:4] == b"MWZ1":
        data = zlib.decompress(data[8:])
    raw = BUILD / (source.stem + ".raw")
    raw.write_bytes(data)
    return raw


def main():
    exe = build()
    sys.exit(subprocess.call([str(exe), str(raw_cell(sys.argv[1])), *sys.argv[2:]]))


if __name__ == "__main__":
    main()

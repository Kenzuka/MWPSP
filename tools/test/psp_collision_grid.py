"""Host check: the collision grid refinement answers every query the same (tools/test/psp_collision_grid.cpp)."""
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "psp-host"
EXE = BUILD / "psp-collision-grid"
SOURCES = [
    ROOT / "tools/test/psp_collision_grid.cpp",
    ROOT / "source/mwphysics/physicssystem.cpp",
    ROOT / "source/platform/cellarena.cpp",
    ROOT / "source/platform/memstat.cpp",
    ROOT / "source/platform/threadid.cpp",
    ROOT / "source/platform/console.cpp",
]


def build():
    BUILD.mkdir(parents=True, exist_ok=True)
    cmd = [
        os.environ.get("CXX", "g++"), "-DPSP", "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror",
        "-Wno-format", "-Wno-deprecated-declarations", "-ffunction-sections", "-fdata-sections",
        "-Wl,--gc-sections", "-include", "cstring",
        "-I", str(ROOT / "tools/test/psp_texture/stub"), "-I", str(ROOT / "tools/test/native/stub"),
        "-I", str(ROOT / "source"),
        *(str(path) for path in SOURCES), "-lz", "-o", str(EXE),
    ]
    subprocess.check_call(cmd, cwd=ROOT)


def main():
    build()
    return subprocess.call([str(EXE)], cwd=ROOT)


if __name__ == "__main__":
    sys.exit(main())

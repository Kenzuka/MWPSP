"""Build and run the shared MWC1 cell loader against a converted cell file."""
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "psp-host"
EXE = BUILD / "psp-cell-load"
SOURCES = [
    ROOT / "tools/test/psp_cell_load.cpp",
    ROOT / "source/mwrender/objects.cpp",
    ROOT / "source/mwphysics/physicssystem.cpp",
    ROOT / "source/platform/cellarena.cpp",
    ROOT / "source/platform/memstat.cpp",
    ROOT / "source/platform/threadid.cpp",
    ROOT / "source/components/files/zfile.cpp",
    ROOT / "source/platform/psp_texture.cpp",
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
    if len(sys.argv) != 3:
        print("usage: psp_cell_load.py <data root> <cell stem>", file=sys.stderr)
        return 2
    build()
    return subprocess.call([str(EXE), sys.argv[1], sys.argv[2]], cwd=ROOT)


if __name__ == "__main__":
    sys.exit(main())

"""Exercise the shared C++ collision reader with valid and malformed MWC1 fixtures."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]


class PspCellCollisionTest(unittest.TestCase):
    def test_synthetic_cell_loads_and_invalid_collision_grid_is_rejected(self):
        with tempfile.TemporaryDirectory(prefix="mwpsp-cell-load-") as temporary:
            valid = Path(temporary) / "triangle.cel"
            invalid = Path(temporary) / "bad-grid.cel"
            env = os.environ.copy()
            env["MWPSP_CELL_FIXTURE_OUT"] = str(valid)
            env["MWPSP_CELL_BAD_FIXTURE_OUT"] = str(invalid)
            generated = subprocess.run(
                [sys.executable, str(ROOT / "tools/test/psp_cell_profile.py")],
                cwd=ROOT, env=env, text=True, capture_output=True, check=False,
            )
            self.assertEqual(generated.returncode, 0, generated.stdout + generated.stderr)

            data_root = Path(temporary) / "data"
            (data_root / "cells").mkdir(parents=True)
            shutil.copyfile(valid, data_root / "cells" / "triangle.cel")
            shutil.copyfile(invalid, data_root / "cells" / "bad-grid.cel")
            texture_name = "synthetic.ptx"
            texture_shard = "%02x" % (zlib.crc32(texture_name.encode("ascii")) & 63)
            texture_path = data_root / "tex" / texture_shard / texture_name
            texture_path.parent.mkdir(parents=True)
            texture_path.write_bytes(
                struct.pack("<4sHBBHHHHI", b"PTX1", 3, 1, 0, 2, 2, 2, 0, 8)
                + bytes(range(1, 9))
            )
            loaded = subprocess.run(
                [sys.executable, str(ROOT / "tools/test/psp_cell_load.py"), str(data_root), "triangle.cel"],
                cwd=ROOT, text=True, capture_output=True, check=False,
            )
            self.assertEqual(loaded.returncode, 0, loaded.stdout + loaded.stderr)
            self.assertIn("PASS: MWC1 cellLoad decoded textured triangle/collision and shared PTX1 cache lifetime", loaded.stdout)

            bad_load = subprocess.run(
                [sys.executable, str(ROOT / "tools/test/psp_cell_load.py"), str(data_root), "bad-grid.cel"],
                cwd=ROOT, text=True, capture_output=True, check=False,
            )
            self.assertNotEqual(bad_load.returncode, 0, bad_load.stdout + bad_load.stderr)
            self.assertIn("cellLoad rejected", bad_load.stderr)
            self.assertIn("rejected cell cleanup released all cached texture bytes", bad_load.stderr)

            runner = ROOT / "tools/test/physim/run.py"
            accepted = subprocess.run(
                [sys.executable, str(runner), str(valid), "0", "0", "0", "inspect"],
                cwd=ROOT, text=True, capture_output=True, check=False,
            )
            self.assertEqual(accepted.returncode, 0, accepted.stdout + accepted.stderr)
            self.assertIn("collision 1 tris", accepted.stdout)

            rejected = subprocess.run(
                [sys.executable, str(runner), str(invalid), "0", "0", "0", "inspect"],
                cwd=ROOT, text=True, capture_output=True, check=False,
            )
            self.assertNotEqual(rejected.returncode, 0, rejected.stdout + rejected.stderr)
            self.assertIn("cannot read", rejected.stderr)


if __name__ == "__main__":
    unittest.main()

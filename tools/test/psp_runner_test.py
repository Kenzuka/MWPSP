"""Host tests for the PPSSPP runner helpers (no emulator, no game data)."""
import tempfile
from pathlib import Path
import unittest

import psp_runner


class TestPspRunner(unittest.TestCase):
    def test_hook_paths(self):
        self.assertEqual(psp_runner.hook_path("/r", "screen").name, "mwpsp-force-screen.txt")
        self.assertEqual(psp_runner.hook_path("/r", "input").name, "mwpsp-input.txt")
        with self.assertRaises(ValueError):
            psp_runner.hook_path("/r", "../escape")

    def test_expectations(self):
        log = "force-screen map\nmap: note markers 1\nframes/s 60;\n"
        self.assertEqual(psp_runner.missing_expectations(log, ["force-screen map", r"frames/s \d+"]), [])
        self.assertEqual(psp_runner.missing_expectations(log, ["force-screen map", "missing line"]),
                         ["missing line"])
        # case-sensitive regex; bad regex is allowed to raise for the caller
        self.assertEqual(psp_runner.missing_expectations(log, ["FORCE-SCREEN"]), ["FORCE-SCREEN"])

    def test_write_hooks_and_root(self):
        with tempfile.TemporaryDirectory(prefix="psp-runner-test-") as tmp:
            root = Path(tmp) / "root"
            data = Path(tmp) / "data"
            data.mkdir()
            eboot = Path(tmp) / "EBOOT.PBP"
            eboot.write_bytes(b"PBP")
            psp_runner.setup_root(eboot, data, root)
            self.assertTrue((root / "EBOOT.PBP").exists())
            self.assertTrue((root / "data").is_symlink())
            self.assertTrue((root / "config/ppsspp/PSP/SYSTEM/ppsspp.ini").exists())
            psp_runner.write_hooks(root, [("screen", "map\n"), ("input", "1000\n")])
            self.assertEqual((root / "mwpsp-force-screen.txt").read_text(encoding="utf-8"), "map\n")
            self.assertEqual((root / "mwpsp-input.txt").read_text(encoding="utf-8"), "1000\n")
            # a second setup clears stale logs and keeps the EBOOT copy
            log_dir = root / "config/ppsspp/PSP/GAME/MWPSP/logs"
            log_dir.mkdir(parents=True)
            (log_dir / "boot.log").write_text("old", encoding="utf-8")
            psp_runner.setup_root(eboot, data, root)
            self.assertFalse((log_dir / "boot.log").exists())
            self.assertEqual((root / "EBOOT.PBP").read_bytes(), b"PBP")


if __name__ == "__main__":
    unittest.main()

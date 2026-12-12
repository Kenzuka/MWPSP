"""Synthetic coverage for the PSP PTX1 world-map conversion path."""
import os
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = tempfile.TemporaryDirectory(prefix="mwpsp-map-profile-")
os.environ["MW3DS_PROFILE"] = "psp"
os.environ["MW3DS_OUT"] = str(Path(OUTPUT.name) / "data")
sys.path.insert(0, str(ROOT / "tools" / "convert"))

import psptexture  # noqa: E402
import worldmap  # noqa: E402


class PspMapProfileTest(unittest.TestCase):
    def test_map_and_detail_tiles_use_bounded_ptx1(self):
        entry = worldmap.encode_map(
            Image.new("RGB", (2048, 1024), (30, 80, 120)),
            (-1000.0, -2000.0),
            128.0,
            [("Example", 0.0, 0.0)],
        )

        self.assertEqual(entry["file"], "map.ptx")
        self.assertEqual(entry["detail"]["tiles"], sorted(entry["detail"]["tiles"], key=lambda tile: tile["file"]))
        files = [entry["file"]] + [tile["file"] for tile in entry["detail"]["tiles"]]
        self.assertEqual(len(files), 5)
        for name in files:
            data = (Path(os.environ["MW3DS_OUT"]) / name).read_bytes()
            self.assertEqual(data[:4], psptexture.MAGIC)
            magic, version, fmt, flags, width, height, stride, reserved, payload = psptexture.HEADER.unpack_from(data)
            self.assertEqual(magic, psptexture.MAGIC)
            self.assertEqual(version, psptexture.VERSION)
            self.assertIn(fmt, (psptexture.FORMAT_RGB565, psptexture.FORMAT_RGBA4444))
            self.assertEqual((flags, reserved), (0, 0))
            self.assertLessEqual(max(width, height, stride), psptexture.MAX_SIDE)
            self.assertEqual(payload, stride * height * 2)
            self.assertEqual(len(data), psptexture.HEADER.size + payload)


if __name__ == "__main__":
    unittest.main()

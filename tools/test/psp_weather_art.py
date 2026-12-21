"""Synthetic check for the converter's weather-particle art output (no game data)."""
import io
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "convert"))


def png_bytes(image):
    buffer = io.BytesIO()
    image.save(buffer, format="PNG")
    return buffer.getvalue()


class FakeArchives:
    def __init__(self, files):
        self.files = files

    def exists(self, name):
        return name in self.files

    def read(self, name):
        return self.files[name]


class PspWeatherArtTest(unittest.TestCase):
    def test_weather_art_writes_psp_particle_pictures(self):
        # mwfiles requires a configured game path at import time; this test never opens it and uses a fake archive.
        old_dir = os.environ.setdefault("MW3DS_MORROWIND_DIR", "/nonexistent-morrowind-for-test")
        old_bm = os.environ.get("MW3DS_BLOODMOON")
        os.environ["MW3DS_BLOODMOON"] = "0"
        try:
            import artassets
        finally:
            if old_bm is None:
                os.environ.pop("MW3DS_BLOODMOON", None)
            else:
                os.environ["MW3DS_BLOODMOON"] = old_bm
            if old_dir == "/nonexistent-morrowind-for-test":
                os.environ.pop("MW3DS_MORROWIND_DIR", None)

        drop = Image.new("RGBA", (16, 16), (255, 255, 255, 0))
        for y in range(16):
            for x in range(5, 11):
                drop.putpixel((x, y), (255, 255, 255, 255 if y > 3 else 60))
        flake = Image.new("RGBA", (8, 8), (255, 255, 255, 0))
        for y in range(2, 6):
            for x in range(2, 6):
                flake.putpixel((x, y), (255, 255, 255, 200))
        cloud = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
        for y in range(8, 24):
            for x in range(8, 24):
                cloud.putpixel((x, y), (200, 120, 80, 90))
        files = {
            r"textures\tx_raindrop_01.dds": png_bytes(drop),
            r"textures\tx_ash_flake.dds": png_bytes(flake),
            r"textures\tx_ash_cloud.dds": png_bytes(cloud),
            r"textures\tx_blight_cloud.dds": png_bytes(cloud),
        }
        saved = (artassets.OUT, artassets.PROFILE, artassets.ART_EXT)
        with tempfile.TemporaryDirectory(prefix="mwpsp-weather-art-") as temporary:
            artassets.OUT = Path(temporary)
            artassets.PROFILE = "psp"
            artassets.ART_EXT = ".ptx"
            try:
                artassets.weather_art(FakeArchives(files))
            finally:
                artassets.OUT, artassets.PROFILE, artassets.ART_EXT = saved
            root = Path(temporary) / "art" / "weather"
            expected = {
                "rain.ptx": (16, 16), "ash_flake.ptx": (8, 8), "ash_cloud.ptx": (32, 32),
                "blight_cloud.ptx": (32, 32), "rain_sheet.ptx": (128, 256), "splash.ptx": (32, 32),
            }
            for name, size in expected.items():
                path = root / name
                self.assertTrue(path.is_file(), name)
                header = struct.unpack_from("<4sHBBHHHHI", path.read_bytes(), 0)
                self.assertEqual(header[0:2], (b"PTX1", 3), name)
                self.assertEqual((header[4], header[5]), size, name)
                self.assertEqual(header[2], 2, name)  # RGBA4444 keeps the soft particle alpha

    def test_bloodmoon_adds_snow_flake_sheet_and_blizzard_cloud(self):
        old_dir = os.environ.setdefault("MW3DS_MORROWIND_DIR", "/nonexistent-morrowind-for-test")
        old_bm = os.environ.get("MW3DS_BLOODMOON")
        os.environ["MW3DS_BLOODMOON"] = "0"
        try:
            import artassets
        finally:
            if old_bm is None:
                os.environ.pop("MW3DS_BLOODMOON", None)
            else:
                os.environ["MW3DS_BLOODMOON"] = old_bm
            if old_dir == "/nonexistent-morrowind-for-test":
                os.environ.pop("MW3DS_MORROWIND_DIR", None)

        sheet = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
        for y in range(8, 24):
            for x in range(8, 24):
                sheet.putpixel((x, y), (255, 255, 255, 180))
        cloud = Image.new("RGBA", (24, 24), (200, 210, 220, 90))
        files = {
            r"textures\tx_bm_snowflakes_01.dds": png_bytes(sheet),
            r"textures\tx_bm_blizzard_01.dds": png_bytes(cloud),
        }
        saved = (artassets.OUT, artassets.PROFILE, artassets.ART_EXT)
        old_bm_again = os.environ.get("MW3DS_BLOODMOON")
        os.environ["MW3DS_BLOODMOON"] = "1"
        try:
            with tempfile.TemporaryDirectory(prefix="mwpsp-weather-bloodmoon-") as temporary:
                artassets.OUT = Path(temporary)
                artassets.PROFILE = "psp"
                artassets.ART_EXT = ".ptx"
                try:
                    artassets.weather_art(FakeArchives(files))
                finally:
                    artassets.OUT, artassets.PROFILE, artassets.ART_EXT = saved
                root = Path(temporary) / "art" / "weather"
                for name in ("snow_flake.ptx", "blizzard_cloud.ptx"):
                    path = root / name
                    self.assertTrue(path.is_file(), name)
                    header = struct.unpack_from("<4sHBBHHHHI", path.read_bytes(), 0)
                    self.assertEqual(header[0:2], (b"PTX1", 3), name)
                    self.assertEqual(header[2], 2, name)
                    self.assertGreater(header[4], 0, name)
                    self.assertGreater(header[5], 0, name)
        finally:
            if old_bm_again is None:
                os.environ.pop("MW3DS_BLOODMOON", None)
            else:
                os.environ["MW3DS_BLOODMOON"] = old_bm_again


if __name__ == "__main__":
    unittest.main()

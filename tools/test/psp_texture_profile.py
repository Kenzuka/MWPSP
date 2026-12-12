"""Synthetic tests for PSP PTX1 texture encoding and its GE pixel payload."""
import struct
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "convert"))

import psptexture  # noqa: E402


class PspTextureProfileTest(unittest.TestCase):
    def test_opaque_texture_uses_little_endian_rgb565(self):
        image = Image.new("RGBA", (2, 1))
        image.putdata([(255, 128, 8, 255), (0, 255, 255, 255)])
        with tempfile.TemporaryDirectory(prefix="mwpsp-ptx1-") as temporary:
            path = Path(temporary) / "opaque.ptx"
            result = psptexture.encode(image, path)
            data = path.read_bytes()
            header = psptexture.HEADER.unpack_from(data)

        self.assertEqual(header, (b"PTX1", 1, psptexture.FORMAT_RGB565, 0, 2, 1, 2, 0, 4))
        self.assertEqual(data[psptexture.HEADER.size:], struct.pack("<2H", 0xFC01, 0x07FF))
        self.assertEqual(result["bytes"], psptexture.HEADER.size + 4)
        self.assertFalse(result["alpha"])

    def test_translucent_texture_uses_little_endian_psp_abgr4444(self):
        image = Image.new("RGBA", (2, 1))
        image.putdata([(255, 128, 64, 127), (0, 16, 240, 255)])
        with tempfile.TemporaryDirectory(prefix="mwpsp-ptx1-") as temporary:
            path = Path(temporary) / "alpha.ptx"
            psptexture.encode(image, path)
            data = path.read_bytes()
            header = psptexture.HEADER.unpack_from(data)

        self.assertEqual(header[2:8], (psptexture.FORMAT_RGBA4444, 0, 2, 1, 2, 0))
        self.assertEqual(header[8], 4)
        self.assertEqual(data[psptexture.HEADER.size:], struct.pack("<2H", 0x748F, 0xFF10))

    def test_opaque_override_discards_source_alpha_by_design(self):
        image = Image.new("RGBA", (1, 1), (255, 0, 0, 0))
        with tempfile.TemporaryDirectory(prefix="mwpsp-ptx1-") as temporary:
            result = psptexture.encode(image, Path(temporary) / "opaque.ptx", alpha=False)
        self.assertEqual(result["format"], psptexture.FORMAT_RGB565)
        self.assertFalse(result["alpha"])

    def test_rejects_non_power_of_two_and_oversized_images(self):
        with tempfile.TemporaryDirectory(prefix="mwpsp-ptx1-") as temporary:
            path = Path(temporary) / "invalid.ptx"
            with self.assertRaises(ValueError):
                psptexture.encode(Image.new("RGB", (3, 2)), path)
            with self.assertRaises(ValueError):
                psptexture.encode(Image.new("RGB", (1024, 1)), path)
            self.assertFalse(path.exists())


if __name__ == "__main__":
    unittest.main()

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

        self.assertEqual(header, (b"PTX1", 3, psptexture.FORMAT_RGB565, 0, 2, 1, 2, 0, 4))
        self.assertEqual(data[psptexture.HEADER.size:], struct.pack("<2H", 0x0C1F, 0xFFE0))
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


    def test_indexed_encoding_is_the_psp_profile_default_half_size(self):
        # The PSP conversion profile encodes world textures as PTX1 format 3 (8-bit indices + 256-entry RGBA8888
        # palette): half the bytes of RGB565 at the same size, so a town cell's whole texture set fits.
        image = Image.new("RGBA", (64, 64))
        image.putdata([((i * 37) & 255, (i * 11) & 255, (i * 5) & 255, 255) for i in range(64 * 64)])
        with tempfile.TemporaryDirectory(prefix="mwpsp-ptx1-") as temporary:
            path = Path(temporary) / "indexed.ptx"
            result = psptexture.encode_indexed(image, path)
            data = path.read_bytes()
            header = psptexture.HEADER.unpack_from(data)
            raw = psptexture.encode(image, Path(temporary) / "direct.ptx")
        self.assertEqual(header[0:4], (b"PTX1", 3, psptexture.FORMAT_INDEXED8, 0))
        self.assertEqual(header[8], len(data) - psptexture.HEADER.size)
        self.assertEqual(result["bytes"], len(data))
        self.assertLess(result["bytes"], raw["bytes"])
        self.assertTrue((header[4], header[5], header[6]) == (64, 64, 64))

    def test_indexed_transparency(self):
        image = Image.new("RGBA", (4, 1))
        image.putdata([(10, 20, 30, 255), (40, 50, 60, 255), (0, 0, 0, 0), (70, 80, 90, 255)])
        with tempfile.TemporaryDirectory(prefix="mwpsp-ptx1-") as temporary:
            path = Path(temporary) / "alpha.ptx"
            result = psptexture.encode_indexed(image, path)
            data = path.read_bytes()
            indices = data[psptexture.HEADER.size:psptexture.HEADER.size + 4]
            palette_at = psptexture.HEADER.size + psptexture.palette_offset(4, 1)
            palette = data[palette_at:palette_at + psptexture.PALETTE_BYTES]
        self.assertTrue(result["alpha"])
        self.assertEqual(indices[2], 255)
        self.assertEqual(palette[255 * 4:255 * 4 + 4], b"\x00\x00\x00\x00")


if __name__ == "__main__":
    unittest.main()

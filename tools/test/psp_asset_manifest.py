"""Synthetic checks for the versioned PSP asset-package manifest."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "convert"))

from asset_manifest import MANIFEST_NAME, record_store_entry, write_manifest  # noqa: E402


class PspAssetManifestTest(unittest.TestCase):
    def test_psp_profile_writes_versioned_formats(self):
        with tempfile.TemporaryDirectory(prefix="mwpsp-manifest-") as temporary:
            data = write_manifest(temporary, "psp", 128)
            saved = json.loads((Path(temporary) / MANIFEST_NAME).read_text(encoding="utf-8"))
            self.assertEqual(data, saved)
            self.assertEqual(saved["magic"], "MWPSP")
            self.assertEqual(saved["manifest_version"], 1)
            self.assertEqual(saved["profile"], "psp")
            self.assertEqual(saved["cell_format"], "MWC1")
            self.assertEqual(saved["cell_versions"], [10, 11])
            self.assertEqual(saved["texture_format"], "PTX1")
            self.assertEqual(saved["texture_version"], 3)
            self.assertEqual(saved["max_texture_edge"], 128)
            self.assertEqual(saved["audio_format"], "SND1-PCM16")
            self.assertNotIn("record_store", saved)

    def test_psp_record_store_manifest_entry(self):
        with tempfile.TemporaryDirectory(prefix="mwpsp-manifest-") as temporary:
            entry = record_store_entry()
            data = write_manifest(temporary, "psp", 128, record_store=entry)
            saved = json.loads((Path(temporary) / MANIFEST_NAME).read_text(encoding="utf-8"))
            self.assertEqual(data, saved)
            self.assertEqual(saved["record_store"], entry)
            for bad in ({**entry, "version": 2}, {**entry, "profile": "3ds"},
                        {**entry, "objects": "../records_objects.mwrs"},
                        {**entry, "actors": "records.txt"},
                        {**entry, "firstperson_items": "../fp.mwrs"},
                        {**entry, "enchantments": "../ench.mwrs"},
                        {**entry, "leveled": "../lvl.mwrs"}):
                with self.subTest(bad=bad), self.assertRaises(ValueError):
                    write_manifest(temporary, "psp", 128, record_store=bad)

    def test_3ds_profile_removes_stale_psp_manifest(self):
        with tempfile.TemporaryDirectory(prefix="mwpsp-manifest-") as temporary:
            path = Path(temporary) / MANIFEST_NAME
            path.write_text("stale", encoding="utf-8")
            self.assertIsNone(write_manifest(temporary, "3ds", 256))
            self.assertFalse(path.exists())

    def test_psp_profile_rejects_invalid_texture_caps(self):
        for cap in (0, 513):
            with self.subTest(cap=cap), tempfile.TemporaryDirectory(prefix="mwpsp-manifest-") as temporary:
                with self.assertRaises(ValueError):
                    write_manifest(temporary, "psp", cap)


if __name__ == "__main__":
    unittest.main()

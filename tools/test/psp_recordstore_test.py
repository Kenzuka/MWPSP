"""Host checks for the proposed P0-A record store (synthetic only; no game data)."""
import json
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "convert"))

import recordstore  # noqa: E402


class PspRecordStoreTest(unittest.TestCase):
    def test_roundtrip_and_case_insensitive_lookup(self):
        records = {
            "Iron_Dagger": {"id": "Iron_Dagger", "name": "Iron Dagger", "value": 10},
            "misc_lw_platter": {"id": "misc_lw_platter", "name": "Limeware Platter", "items": [[1, "misc_lw_platter"]]},
            "arrille": {"id": "arrille", "name": "Arrille", "female": False, "tags": ["merchant", "spouse"]},
        }
        with tempfile.TemporaryDirectory(prefix="mwpsp-records-") as d:
            path = Path(d) / "records.bin"
            count, size = recordstore.write_record_store(path, records)
            self.assertEqual(count, 3)
            self.assertGreater(size, recordstore.HEADER.size)
            self.assertEqual(recordstore.read_record(path, "iron_dagger"), records["Iron_Dagger"])
            self.assertEqual(recordstore.read_record(path, "MISC_LW_PLATTER"), records["misc_lw_platter"])
            self.assertEqual(recordstore.read_record(path, "arrille"), records["arrille"])
            self.assertIsNone(recordstore.read_record(path, "missing"))

    def test_output_is_deterministic(self):
        records = {"b": {"x": 2, "y": 1}, "a": {"x": 1, "y": 2}}
        with tempfile.TemporaryDirectory(prefix="mwpsp-records-") as d:
            p1, p2 = Path(d) / "one.bin", Path(d) / "two.bin"
            recordstore.write_record_store(p1, records)
            recordstore.write_record_store(p2, dict(reversed(list(records.items()))))
            self.assertEqual(p1.read_bytes(), p2.read_bytes())

    def test_duplicate_and_invalid_records_rejected(self):
        with tempfile.TemporaryDirectory(prefix="mwpsp-records-") as d:
            path = Path(d) / "records.bin"
            recordstore.write_record_store(path, {"a": {"id": "a"}})
            data = bytearray(path.read_bytes())
            # Invalid magic
            bad = bytearray(data); bad[0] ^= 0xFF
            path.write_bytes(bad)
            with self.assertRaises(ValueError):
                recordstore.read_index(path)
            # Unsupported version
            bad = bytearray(data); bad[4] = 2
            path.write_bytes(bad)
            with self.assertRaises(ValueError):
                recordstore.read_index(path)
            # Truncated payload/index
            path.write_bytes(data[:-3])
            with self.assertRaises(ValueError):
                recordstore.read_index(path)
            # Wrong checksum detected on read
            path.write_bytes(data)
            payload_offset, _ = recordstore.read_index(path)
            flipped = bytearray(path.read_bytes())
            flipped[payload_offset] ^= 0xFF
            path.write_bytes(flipped)
            with self.assertRaises(ValueError):
                recordstore.read_record(path, "a")
        # Duplicate lowercase ids rejected on write
        with tempfile.TemporaryDirectory(prefix="mwpsp-records-") as d:
            with self.assertRaises(ValueError):
                recordstore.write_record_store(Path(d) / "r.bin", {"A": {}, "a": {}})


if __name__ == "__main__":
    unittest.main()

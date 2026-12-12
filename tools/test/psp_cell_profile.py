"""Synthetic MWC1 cell writer check for the PSP textured-mesh path."""
import struct
import os
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "convert"))

import convert_cell  # noqa: E402


class PspCellProfileTest(unittest.TestCase):
    def test_textured_triangle_cell_writes_geometry_and_collision(self):
        vertices = np.zeros(3, dtype=convert_cell.VERTEX)
        vertices["pos"] = [(0, 0, 0), (32, 0, 0), (0, 32, 0)]
        vertices["uv"] = [(0, 0), (1, 0), (0, 1)]
        vertices["color"] = (255, 255, 255, 255)
        batch = {
            "tex": 0,
            "flags": 0,
            "alpha_ref": 0,
            "verts": vertices,
            "idx": np.array([0, 1, 2], dtype=np.uint16),
        }
        collision_pos = np.array([(0, 0, 0), (32, 0, 0), (0, 32, 0)], dtype=np.float32)
        collision_tris = np.array([(0, 1, 2)], dtype=np.uint16)
        info = {
            "interior": True,
            "water": False,
            "spawn": (4.0, 5.0, 6.0),
            "yaw": 0.25,
            "ambient": (20, 30, 40, 255),
            "fog": (0, 0, 0, 255),
            "fog_density": 0.0,
            "fog_start": 0.0,
            "fog_end": 0.0,
            "water_z": 0.0,
            "bounds": (0.0, 0.0, 0.0, 0.0),
        }

        with tempfile.TemporaryDirectory(prefix="mwpsp-mwc1-") as temporary:
            path = Path(temporary) / "triangle.cel"
            convert_cell.write_cell(
                path, info, ["synthetic.ptx"], [batch],
                (collision_pos, collision_tris), [], [], [],
            )
            data = path.read_bytes()

        self.assertEqual(data[:8], b"MWC1" + struct.pack("<I", 10))
        self.assertEqual(struct.unpack_from("<I", data, 8)[0], convert_cell.CELL_INTERIOR)
        texture_count_offset = 8 + struct.calcsize("<I5f4B4Bf3f4f")
        texture_count = struct.unpack_from("<I", data, texture_count_offset)[0]
        self.assertEqual(texture_count, 1)
        texture_name = data[texture_count_offset + 4:texture_count_offset + 68]
        self.assertEqual(texture_name.split(b"\0", 1)[0], b"synthetic.ptx")

        batch_count_offset = texture_count_offset + 4 + 64
        self.assertEqual(struct.unpack_from("<I", data, batch_count_offset)[0], 1)
        batch_header_offset = batch_count_offset + 4
        header = struct.unpack_from("<iBBHII6f8f", data, batch_header_offset)
        self.assertEqual(header[:6], (0, 0, 0, 0, 3, 3))
        self.assertEqual(header[6:12], (0.0, 0.0, 0.0, 32.0, 32.0, 0.0))
        self.assertTrue(all(scale > 0 for scale in header[15:18]))
        self.assertTrue(all(uv_scale > 0 for uv_scale in header[18:20]))

        vertex_data_offset = batch_header_offset + struct.calcsize("<iBBHII6f8f") + 12
        encoded_vertices = data[vertex_data_offset:vertex_data_offset + 3 * 16]
        self.assertEqual(len(encoded_vertices), 3 * 16)
        self.assertNotEqual(encoded_vertices, b"\0" * (3 * 16))

        collision_offset = vertex_data_offset + 3 * 16 + 8
        self.assertEqual(struct.unpack_from("<I", data, collision_offset)[0], 3)
        triangle_count_offset = collision_offset + 4 + 6 * 4 + 3 * 6 + 2
        self.assertEqual(struct.unpack_from("<I", data, triangle_count_offset)[0], 1)

        fixture_out = os.environ.get("MWPSP_CELL_FIXTURE_OUT")
        if fixture_out:
            Path(fixture_out).write_bytes(data)
        bad_fixture_out = os.environ.get("MWPSP_CELL_BAD_FIXTURE_OUT")
        if bad_fixture_out:
            bad_data = bytearray(data)
            collision_grid_offset = collision_offset + 64
            struct.pack_into("<f", bad_data, collision_grid_offset + 8, 0.0)
            Path(bad_fixture_out).write_bytes(bad_data)


if __name__ == "__main__":
    unittest.main()

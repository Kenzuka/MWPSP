"""Synthetic check that adjacent terrain chunks share base/order and composite identically on their seam."""
import sys
from pathlib import Path
import unittest
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/convert"))
import terrain


def make_terrain():
    t = terrain.Terrain.__new__(terrain.Terrain)
    t.x0 = t.y0 = 0
    t.nx = t.ny = 1
    n = terrain.VERTS
    t.h = np.zeros((n, n))
    t.n = np.zeros((n, n, 3))
    t.n[..., 2] = 1.0
    t.c = np.ones((n, n, 3))
    # 16x16 texture tiles: alternate two textures across the chunk boundary at tile 4 (x=1024 units)
    t.tiles = np.ones((terrain.TILES, terrain.TILES), dtype=np.int32)
    t.tiles[:, 3:5] = 2
    t.tiles[6:9, 2:7] = 3
    t.has_land = np.ones((1, 1), dtype=bool)
    t.origin = np.array([0.0, 0.0])
    values, counts = np.unique(t.tiles, return_counts=True)
    t.texture_order = [int(v) for v in values[np.lexsort((values, -counts))]]
    return t


class TerrainSeamTest(unittest.TestCase):
    def test_adjacent_chunks_share_base_and_seam_colour(self):
        t = make_terrain()
        sun_dir = np.array([0.0, 0.0, 1.0])
        sun = np.array([1.0, 1.0, 1.0])
        ambient = np.array([0.2, 0.2, 0.2])
        left = t.chunk(0, 0, 1, sun_dir, sun, ambient)
        right = t.chunk(1, 0, 1, sun_dir, sun, ambient)
        self.assertGreater(len(left), 1)
        self.assertGreater(len(right), 1)
        self.assertEqual(left[0][0], t.texture_order[0])
        self.assertEqual(right[0][0], t.texture_order[0])
        # texel colours per texture id
        colours = {1: np.array([1.0, 0.0, 0.0]), 2: np.array([0.0, 1.0, 0.0]), 3: np.array([0.0, 0.0, 1.0])}

        def seam_colour(layers, y_vertex=8):
            x = 16 * terrain.QUAD  # shared chunk boundary x=16 quads
            y = y_vertex * terrain.QUAD
            samples = []
            for tex, pos, _uv, col, _tris in layers:
                hit = np.where((np.abs(pos[:, 0] - x) < 1e-3) & (np.abs(pos[:, 1] - y) < 1e-3))[0]
                if len(hit):
                    c = col[hit[0]]
                    # rgb already includes lighting; recover blend alpha as the 4th channel
                    samples.append((int(tex), c[:3], float(c[3])))
            self.assertTrue(samples)
            # Base layer is opaque; overlays composite over what is below with their alpha
            total = colours[samples[0][0]]
            for tex, rgb, alpha in samples[1:]:
                total = rgb * alpha + total * (1.0 - alpha)
            return total

        # Sample two vertices lying on the shared chunk edge (x = 16 quads)
        for y_vertex in (2, 8, 14):
            lc = seam_colour(left, y_vertex)
            rc = seam_colour(right, y_vertex)
            np.testing.assert_allclose(lc, rc, atol=1e-6)


if __name__ == "__main__":
    unittest.main()

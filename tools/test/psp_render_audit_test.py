"""Regression cases for software-renderer and physical PSP profile evidence."""
import unittest

import psp_render_audit as audit


LOG = """cell: town.cel: 30 batches, 2 actors, textures 512 KB (0 missing, 0 deferred)
psp renderer: cell textures 97/97 bound, 1210 KB resident, 6144 KB budget
psp renderer diagnostic: current=7 draws=25
profile draw per frame: actors 0.90 doors 0.01 state 1.15, deform 0.35
profile guard triangles per frame: checked 100 clipped 4 culled 25
"""


WEATHER_LOG = """weather: precipitation Rain (rain 0.69 ash 0.00 blight 0.00 snow 0.00 blizzard 0.00)
weather: rain_sheet texture loaded
weather: rain texture loaded
weather: splash texture loaded
"""

SKY_LOG = """sky: texture tx_sun_05.ptx loaded
sky: texture tx_sky_clear.ptx loaded
sky: texture tx_stars.ptx loaded
"""


class TestRenderAudit(unittest.TestCase):
    def setUp(self):
        audit.EXPECT.update(("guard", "animation"))
        self.addCleanup(audit.EXPECT.clear)
        self.addCleanup(audit.findings.clear)

    def test_fixed_residency(self):
        audit.audit_log_evidence(LOG)
        self.assertEqual(audit.findings, [])

    def test_weather_evidence(self):
        audit.EXPECT.add("weather")
        audit.audit_log_evidence(LOG + WEATHER_LOG)
        self.assertEqual(audit.findings, [])
        for log in (LOG, LOG + WEATHER_LOG.replace(" texture loaded", " texture unavailable"),
                    LOG + WEATHER_LOG.replace("weather: precipitation Rain", "weather: clear")):
            with self.subTest(log=log):
                audit.findings.clear()
                audit.audit_log_evidence(log)
                self.assertTrue(audit.findings)

    def test_sky_evidence(self):
        audit.EXPECT.add("sky")
        audit.audit_log_evidence(LOG + SKY_LOG)
        self.assertEqual(audit.findings, [])
        for log in (LOG, LOG + SKY_LOG.replace("sky: texture", "sky: missing")):
            with self.subTest(log=log):
                audit.findings.clear()
                audit.audit_log_evidence(log)
                self.assertTrue(audit.findings)

    def test_missing_evidence(self):
        for log in (LOG.replace("clipped 4", "clipped 0"), LOG.replace("culled 25", "culled 0"),
                    LOG.replace("0.35", "0.00"), LOG + "world: town: 4 textures let go",
                    LOG + "psp renderer: cell textures 23/24 bound",
                    LOG + "psp renderer: transparent draw queue exceeded 512 entries"):
            with self.subTest(log=log):
                audit.findings.clear()
                audit.audit_log_evidence(log)
                self.assertTrue(audit.findings)


if __name__ == "__main__":
    unittest.main()

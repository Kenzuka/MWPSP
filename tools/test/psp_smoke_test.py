"""Host checks for the PSP smoke scenario matrix definitions (no emulator or game data needed)."""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "test"))

import psp_runner  # noqa: E402
import psp_smoke  # noqa: E402


class PspSmokeDefinitionTest(unittest.TestCase):
    def test_scenario_definitions_are_well_formed(self):
        for name, spec in psp_smoke.SCENARIOS.items():
            with self.subTest(scenario=name):
                self.assertRegex(name, r"^[a-z0-9][a-z0-9-]*$")
                self.assertEqual(len(spec), 3)
                hooks, input_text, expectations = spec
                self.assertIsInstance(hooks, list)
                self.assertIsInstance(expectations, list)
                self.assertTrue(expectations)
                for hook_name, _value in hooks:
                    self.assertRegex(hook_name, r"^[a-z0-9][a-z0-9-]*$")
                    psp_runner.hook_path("/tmp", hook_name)
                if input_text is not None:
                    self.assertIsInstance(input_text, str)
                    self.assertTrue(input_text.endswith("\n"))
                for pattern in expectations:
                    re.compile(pattern)

    def test_location_scenarios_are_marked(self):
        for name, requirement in psp_smoke.LOCATION_SCENARIOS.items():
            with self.subTest(scenario=name):
                self.assertIn(name, psp_smoke.SCENARIOS)
                self.assertIsInstance(requirement, str)
                self.assertTrue(requirement)

    def test_default_matrix_excludes_location_scenarios(self):
        default = [n for n in psp_smoke.SCENARIOS if n not in psp_smoke.LOCATION_SCENARIOS]
        self.assertGreater(len(default), 1)
        self.assertFalse(set(default) & set(psp_smoke.LOCATION_SCENARIOS))
        self.assertEqual(len(default) + len(psp_smoke.LOCATION_SCENARIOS), len(psp_smoke.SCENARIOS))


if __name__ == "__main__":
    unittest.main()

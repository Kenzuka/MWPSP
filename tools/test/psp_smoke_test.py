"""Host checks for the PSP smoke scenario matrix definitions (no emulator or game data needed)."""
import ast
import re
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "test"))

import psp_runner  # noqa: E402
import psp_smoke  # noqa: E402


class PspSmokeDefinitionTest(unittest.TestCase):
    def test_exterior_reload_needs_both_cells_and_post_load_play(self):
        name = "full-exterior-save-load"
        cells = ("cell: ext_m2_m10.cel: textures (0 missing, 0 deferred)\n"
                 "cell: ext_m2_m9.cel: textures (0 missing, 0 deferred)\n"
                 "world: outside in Seyda Neen (2 cells loaded)\n")
        start = cells + "force-save-load armed\nworld: game data kept from the last session\n"
        splash = "save: loaded save_001.json, Seyda Neen\nframes/s 1;\n"
        played = "cellmem: Seyda Neen entered, 480 KB linear free\nframes/s 42;\n"

        def passes(log):
            with patch.object(psp_runner, "run_ppsspp", return_value=(True, log, None)):
                return psp_smoke.run_scenarios("test", "data", [name])[0][1]

        self.assertTrue(passes(start + cells + splash + played))
        self.assertFalse(passes(start + splash + played))
        self.assertFalse(passes(start + cells.replace("0 deferred", "1 deferred") + splash + played))
        self.assertFalse(passes(start + cells + splash))
        self.assertFalse(passes(start + cells + splash + "memory: no block of 227 KB\n" + played))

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

    def test_no_duplicate_scenario_keys(self):
        source = (ROOT / "tools" / "test" / "psp_smoke.py").read_text()
        tree = ast.parse(source)
        for node in ast.walk(tree):
            if not isinstance(node, ast.Assign):
                continue
            names = [t.id for t in node.targets if isinstance(t, ast.Name)]
            if not any(n in ("SCENARIOS", "LOCATION_SCENARIOS") for n in names):
                continue
            value = node.value
            if isinstance(value, ast.Subscript) and isinstance(value.value, ast.Name) and value.value.id == "LOCATION_SCENARIOS":
                continue
            if not isinstance(value, ast.Dict):
                continue
            keys = [k.value for k in value.keys if isinstance(k, ast.Constant) and isinstance(k.value, str)]
            with self.subTest(name=names[0]):
                self.assertEqual(len(keys), len(set(keys)), "duplicate scenario keys in " + names[0])

    def test_docs_report_current_scenario_counts(self):
        total = len(psp_smoke.SCENARIOS)
        location = len(psp_smoke.LOCATION_SCENARIOS)
        default = total - location
        for rel in ("docs/psp/STATUS.md", "docs/psp/BACKLOG.md", "docs/psp/research/CASE_COVERAGE.md"):
            text = (ROOT / rel).read_text()
            with self.subTest(doc=rel):
                self.assertIn(f"{default} default", text)
                self.assertIn(f"{location} location-specific", text)
                self.assertIn(f"{total} total", text)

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

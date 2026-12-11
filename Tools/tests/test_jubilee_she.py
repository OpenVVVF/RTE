#!/usr/bin/env python3

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, "..")
import generate_jubilee_she as she

ROOT = Path(__file__).resolve().parents[2]


class TestJubileeShe(unittest.TestCase):
    def check_table(self, table, angle_count, polarity, min_index, max_index):
        harmonics = [1, 5, 7, 11][:angle_count]
        for index in range(min_index, max_index + 1):
            angles = table[index]
            self.assertTrue(she.valid(angles))
            error = she.residual(angles, index * she.TABLE_STEP, polarity, harmonics)
            self.assertLess(float(abs(error).max()), 1e-7)

    def test_five_pulse_table(self):
        table = she.make_table(
            2, 1.0, [23.604, 38.823], center_m=0.96, min_index=45, max_index=51
        )
        self.check_table(table, 2, 1.0, 45, 51)

    def test_seven_and_nine_pulse_tables(self):
        seven = she.make_table(
            3, -1.0, [16.246, 37.639, 46.007], min_index=1, max_index=51
        )
        nine = she.make_table(
            4, 1.0, [11.940, 22.715, 41.825, 48.405], min_index=1, max_index=50
        )
        self.check_table(seven, 3, -1.0, 1, 51)
        self.check_table(nine, 4, 1.0, 1, 50)

    def test_graph_contains_full_provisional_sequence(self):
        graph = json.loads((ROOT / "Assets/Examples/induction_vhz.json").read_text())
        nodes = {node["id"]: node for node in graph["nodes"]}
        scheduler = nodes["ModulationScheduler"]
        self.assertEqual(scheduler["type"], "induction.JubileeScheduler")
        self.assertIn("JubileeModulator", nodes)
        expected = {
            "AsyncTo21Hz": 300.0 / 21.0,
            "Sync21To15Hz": 20.0,
            "Sync15To9Hz": 300.0 / 9.0,
            "She9To7Hz": 300.0 / 7.0,
            "She7To5Hz": 60.0,
            "She5ToWide3Hz": 100.0,
            "Wide3To1Hz": 300.0,
        }
        for key, value in expected.items():
            self.assertAlmostEqual(float(scheduler["parameters"][key]), value, places=5)


if __name__ == "__main__":
    unittest.main()

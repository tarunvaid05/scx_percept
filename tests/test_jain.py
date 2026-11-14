#!/usr/bin/env python3
"""python3 tests/test_jain.py — eval/jain.py fairness index."""
import importlib.util
import os
import subprocess
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAIN = os.path.join(ROOT, "eval", "jain.py")
spec = importlib.util.spec_from_file_location("jain", JAIN)
jain_mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(jain_mod)
jain = jain_mod.jain


class JainTest(unittest.TestCase):
    def test_values(self):
        self.assertAlmostEqual(jain([1, 1, 1, 1]), 1.0)
        self.assertAlmostEqual(jain([4, 0, 0, 0]), 0.25)
        self.assertAlmostEqual(jain([3, 1]), 0.8)
        self.assertAlmostEqual(jain([7]), 1.0)

    def test_degenerate(self):
        self.assertEqual(jain([]), 0.0)
        self.assertEqual(jain([0, 0]), 0.0)

    def test_cli(self):
        out = subprocess.run([sys.executable, JAIN], input="3\n1\n", capture_output=True, text=True)
        self.assertEqual(out.returncode, 0, out.stderr)
        self.assertEqual(out.stdout.strip(), "0.8000")


if __name__ == "__main__":
    unittest.main()

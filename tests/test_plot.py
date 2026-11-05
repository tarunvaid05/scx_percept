#!/usr/bin/env python3
"""python3 tests/test_plot.py — eval/plot.py on a synthetic CSV makes both figures."""
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = "sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,tag\n"
ROWS = (
    "eevdf,stress,1,50,3000,9000,1000,8000,0,0,\n"
    "percept,stress,1,40,400,900,1000,6000,3,0,\n"
    "percept,stress,2,45,500,950,1000,6100,2,0,t-hi-us=1000\n"
    "percept,stress,3,60,800,1500,1000,7000,1,0,t-hi-us=4000\n"
)


class PlotTest(unittest.TestCase):
    def test_makes_both_figures(self):
        with tempfile.TemporaryDirectory() as d:
            csv_path = os.path.join(d, "r.csv")
            with open(csv_path, "w") as f:
                f.write(HEADER + ROWS)
            out = subprocess.run([sys.executable, os.path.join(ROOT, "eval", "plot.py"), csv_path, d],
                                 capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stderr)
            self.assertTrue(os.path.getsize(os.path.join(d, "latency_by_sched.png")) > 1000)
            self.assertTrue(os.path.getsize(os.path.join(d, "tradeoff_t-hi-us.png")) > 1000)


if __name__ == "__main__":
    unittest.main()

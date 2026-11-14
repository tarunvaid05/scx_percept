#!/usr/bin/env python3
"""python3 tests/test_plot.py — eval/plot.py on a synthetic CSV makes both figures,
and a state timeline from per-run scheduler logs."""
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = "sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,jain,tag\n"
ROWS = (
    "eevdf,stress,1,50,3000,9000,1000,8000,0,0,,\n"
    "percept,stress,1,40,400,900,1000,6000,3,0,0.97,\n"
    "percept,stress,2,45,500,950,1000,6100,2,0,,t-hi-us=1000\n"
    "percept,stress,3,60,800,1500,1000,7000,1,0,,t-hi-us=4000\n"
)
LOG = (
    "state=NORMAL p95_us=0 enq_percept=1 enq_bg=2 transitions=0 guard_flagged=0 budget_deferred=0 classmap_err=0\n"
    "transition t_ms=1200.0 state=PRESSURE\n"
    "transition t_ms=3400.5 state=NORMAL\n"
    "state=NORMAL p95_us=0 enq_percept=9 enq_bg=9 transitions=2 guard_flagged=0 budget_deferred=0 classmap_err=0\n"
)


def run_plot(*args):
    return subprocess.run([sys.executable, os.path.join(ROOT, "eval", "plot.py"), *args],
                          capture_output=True, text=True)


class PlotTest(unittest.TestCase):
    def test_makes_both_figures(self):
        with tempfile.TemporaryDirectory() as d:
            csv_path = os.path.join(d, "r.csv")
            with open(csv_path, "w") as f:
                f.write(HEADER + ROWS)
            out = run_plot(csv_path, d)
            self.assertEqual(out.returncode, 0, out.stderr)
            self.assertTrue(os.path.getsize(os.path.join(d, "latency_by_sched.png")) > 1000)
            self.assertTrue(os.path.getsize(os.path.join(d, "tradeoff_t-hi-us.png")) > 1000)
            self.assertFalse(os.path.exists(os.path.join(d, "state_timeline.png")))

    def test_timeline_from_logs(self):
        with tempfile.TemporaryDirectory() as d:
            csv_path = os.path.join(d, "r.csv")
            with open(csv_path, "w") as f:
                f.write(HEADER + ROWS)
            logdir = os.path.join(d, "logs")
            os.makedirs(logdir)
            with open(os.path.join(logdir, "percept_stress_1.log"), "w") as f:
                f.write(LOG)
            out = run_plot(csv_path, d, logdir)
            self.assertEqual(out.returncode, 0, out.stderr)
            self.assertTrue(os.path.getsize(os.path.join(d, "state_timeline.png")) > 1000)
            self.assertIn("state_timeline.png", out.stdout)


if __name__ == "__main__":
    unittest.main()

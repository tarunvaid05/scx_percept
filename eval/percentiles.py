#!/usr/bin/env python3
"""Read 'L <ns>' lines (eval/trace_latency.bt output) on stdin, print
'pid_set,p50,p95,p99,n' with percentiles in microseconds."""
import sys


def percentile(sorted_vals, q):
    if not sorted_vals:
        return 0.0
    k = (len(sorted_vals) - 1) * q
    lo, hi = int(k), min(int(k) + 1, len(sorted_vals) - 1)
    return sorted_vals[lo] + (sorted_vals[hi] - sorted_vals[lo]) * (k - lo)


def main():
    pid_set = sys.argv[1] if len(sys.argv) > 1 else "-"
    vals = []
    for line in sys.stdin:
        if line.startswith("L "):
            try:
                vals.append(int(line.split()[1]) / 1000.0)
            except (IndexError, ValueError):
                pass
    vals.sort()
    print("%s,%.1f,%.1f,%.1f,%d" % (pid_set, percentile(vals, 0.50),
                                     percentile(vals, 0.95), percentile(vals, 0.99), len(vals)))


if __name__ == "__main__":
    main()

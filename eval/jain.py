#!/usr/bin/env python3
"""Jain's fairness index over per-tree background throughput.

    jain(xs) = (sum x)^2 / (n * sum x^2)      1.0 = perfectly fair, 1/n = one tree got everything

CLI: one number per line on stdin (eval/workloads/fair.sh writes $WORK_METRIC.trees),
prints the index with 4 decimals. Empty or all-zero input prints 0.0000.
"""
import sys


def jain(xs):
    xs = [float(x) for x in xs]
    n = len(xs)
    if n == 0:
        return 0.0
    sq = sum(x * x for x in xs)
    if sq == 0:
        return 0.0
    return sum(xs) ** 2 / (n * sq)


def main():
    vals = []
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            vals.append(float(line))
        except ValueError:
            pass
    print("%.4f" % jain(vals))


if __name__ == "__main__":
    main()

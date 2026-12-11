#!/usr/bin/env python3
"""Summarise an overnight matrix: eval/night_summary.py NIGHT.csv [NIGHT-env.csv]

Prints, as tab-separated sections (standard library only):
  COUNTS   rows per configuration and the run numbers that are missing
  ENV      per-round temperature, frequency, load and thermal-throttle count
  SUMMARY  median [min..max] over all runs of every metric, per configuration
  HALVES   median over the first half of the rounds and over the second half
           (choose a configuration on the first, report it on the second)
  PROBE    bpftrace wake-to-run p95 against the probe's own late_p95

A configuration is (sched, workload, tag, probe). Latencies are microseconds.
"""
import csv
import statistics
import sys
from collections import defaultdict

METRICS = ["p50", "p95", "p99", "late_p50", "late_p95", "late_p99",
           "stretch_p99", "bg_throughput", "transitions", "jain"]


def num(s):
    try:
        return float(s)
    except (TypeError, ValueError):
        return None


def load(path):
    """Return {config: {run: {metric: value}}}."""
    cfgs = defaultdict(dict)
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            key = (row["sched"], row["workload"], row.get("tag", ""), row.get("probe", ""))
            cfgs[key][int(row["run"])] = {m: num(row.get(m)) for m in METRICS}
    return cfgs


def stat(values):
    """(median, min, max, n) of the non-missing values, or None."""
    v = [x for x in values if x is not None]
    if not v:
        return None
    return statistics.median(v), min(v), max(v), len(v)


def fmt(x):
    if x is None:
        return "-"
    return f"{x:.4f}" if abs(x) < 1 and x != 0 else f"{x:.1f}"


def cell(s):
    return "-" if s is None else f"{fmt(s[0])} [{fmt(s[1])}..{fmt(s[2])}]"


def name(key):
    sched, workload, tag, probe = key
    return f"{sched}\t{workload}\t{tag or 'default'}\t{probe}"


def sort_key(key):
    return (key[1], key[3], key[0], key[2])


def env_section(path):
    rounds = defaultdict(list)
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            rounds[int(row["round"])].append(row)
    print("\n## ENV\nround\truns\ttemp_c med [min..max]\tfreq_mhz med [min..max]\tload1 med\tthrottle first..last")
    prev_last = None
    for r in sorted(rounds):
        rows = rounds[r]
        temp = stat([num(x["temp_c"]) for x in rows])
        freq = stat([num(x["freq_mhz"]) for x in rows])
        load1 = stat([num(x["load1"]) for x in rows])
        thr = [int(num(x["pkg_throttle_count"]) or 0) for x in rows]
        flag = ""
        if thr[-1] != thr[0] or (prev_last is not None and thr[0] != prev_last):
            flag = "\tTHROTTLED"
        prev_last = thr[-1]
        print(f"{r}\t{len(rows)}\t{cell(temp)}\t{cell(freq)}\t{fmt(load1[0])}\t{thr[0]}..{thr[-1]}{flag}")


def main(argv):
    if len(argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    cfgs = load(argv[1])
    all_runs = sorted({r for runs in cfgs.values() for r in runs})
    half = all_runs[len(all_runs) // 2 - 1] if all_runs else 0
    keys = sorted(cfgs, key=sort_key)

    print(f"## COUNTS ({len(cfgs)} configurations, runs {all_runs[0]}..{all_runs[-1]}, "
          f"{sum(len(r) for r in cfgs.values())} rows)")
    print("sched\tworkload\ttag\tprobe\trows\tmissing_runs")
    for k in keys:
        missing = [r for r in all_runs if r not in cfgs[k]]
        if missing:
            print(f"{name(k)}\t{len(cfgs[k])}\t{','.join(map(str, missing))}")
    print("(configurations not listed have every run)")

    if len(argv) > 2:
        env_section(argv[2])

    print("\n## SUMMARY median [min..max] over all runs")
    print("sched\tworkload\ttag\tprobe\tn\t" + "\t".join(METRICS))
    for k in keys:
        runs = cfgs[k]
        cells = [cell(stat([runs[r][m] for r in runs])) for m in METRICS]
        print(f"{name(k)}\t{len(runs)}\t" + "\t".join(cells))

    print(f"\n## HALVES median over runs <= {half} | runs > {half}")
    hm = ["p99", "late_p99", "stretch_p99", "bg_throughput", "transitions"]
    print("sched\tworkload\ttag\tprobe\t" + "\t".join(hm))
    for k in keys:
        runs = cfgs[k]
        cells = []
        for m in hm:
            a = stat([runs[r][m] for r in runs if r <= half])
            b = stat([runs[r][m] for r in runs if r > half])
            cells.append(f"{fmt(a[0]) if a else '-'} | {fmt(b[0]) if b else '-'}")
        print(f"{name(k)}\t" + "\t".join(cells))

    print("\n## PROBE bpftrace p95 against the probe's late_p95 (medians)")
    print("sched\tworkload\ttag\tprobe\tp95\tlate_p95\tlate_p95 - p95")
    for k in keys:
        runs = cfgs[k]
        a = stat([runs[r]["p95"] for r in runs])
        b = stat([runs[r]["late_p95"] for r in runs])
        if a and b:
            print(f"{name(k)}\t{fmt(a[0])}\t{fmt(b[0])}\t{fmt(b[0] - a[0])}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

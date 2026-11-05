#!/usr/bin/env python3
"""eval/plot.py results.csv outdir/

Figures:
  latency_by_sched.png   p95 per scheduler, one panel per workload (untagged rows)
  tradeoff_<param>.png   p95 vs background throughput per sweep value (rows
                         tagged "param=value"), mean with std error bars
"""
import csv
import os
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402


def load(path):
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    for r in rows:
        for k in ("p50", "p95", "p99", "bg_throughput"):
            r[k] = float(r.get(k) or 0)
        r["tag"] = r.get("tag") or ""
    return rows


def mean_std(vals):
    n = len(vals)
    if n == 0:
        return 0.0, 0.0
    m = sum(vals) / n
    var = sum((v - m) ** 2 for v in vals) / n
    return m, var ** 0.5


def plot_latency(rows, outdir):
    base = [r for r in rows if not r["tag"]]
    if not base:
        return None
    workloads = sorted({r["workload"] for r in base})
    scheds = sorted({r["sched"] for r in base})
    fig, axes = plt.subplots(1, len(workloads), figsize=(4 * len(workloads), 4), squeeze=False)
    for ax, w in zip(axes[0], workloads):
        data = [[r["p95"] for r in base if r["workload"] == w and r["sched"] == s] for s in scheds]
        ax.boxplot(data, labels=scheds)
        ax.set_title(w)
        ax.set_ylabel("foreground p95 wait (us)")
        ax.set_yscale("log")
    fig.tight_layout()
    out = os.path.join(outdir, "latency_by_sched.png")
    fig.savefig(out, dpi=120)
    plt.close(fig)
    return out


def plot_tradeoffs(rows, outdir):
    by_param = defaultdict(lambda: defaultdict(list))
    for r in rows:
        if "=" not in r["tag"]:
            continue
        param, value = r["tag"].split("=", 1)
        by_param[param][value].append(r)
    outs = []
    for param, values in by_param.items():
        fig, ax = plt.subplots(figsize=(5, 4))
        for value in sorted(values, key=lambda v: float(v) if v.replace(".", "", 1).isdigit() else v):
            rs = values[value]
            xm, xs = mean_std([r["bg_throughput"] for r in rs])
            ym, ys = mean_std([r["p95"] for r in rs])
            ax.errorbar(xm, ym, xerr=xs, yerr=ys, fmt="o", capsize=3, label="%s=%s" % (param, value))
        ax.set_xlabel("background throughput")
        ax.set_ylabel("foreground p95 wait (us)")
        ax.set_title("tradeoff: %s" % param)
        ax.legend()
        fig.tight_layout()
        out = os.path.join(outdir, "tradeoff_%s.png" % param)
        fig.savefig(out, dpi=120)
        plt.close(fig)
        outs.append(out)
    return outs


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    rows = load(sys.argv[1])
    os.makedirs(sys.argv[2], exist_ok=True)
    made = []
    out = plot_latency(rows, sys.argv[2])
    if out:
        made.append(out)
    made += plot_tradeoffs(rows, sys.argv[2])
    for m in made:
        print(m)


if __name__ == "__main__":
    main()

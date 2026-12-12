#!/usr/bin/env python3
"""eval/plot.py results.csv outdir/ [logdir/]

Figures:
  latency_by_sched.png   p95 per scheduler, one panel per workload (untagged rows;
                         PLOT_PERCEPT_TAG=<tag> takes the percept rows from that
                         tag instead; EEVDF rows tagged "cg" show as eevdf-cg)
  tradeoff_<param>.png   p95 vs background throughput per sweep value (rows
                         tagged "param=value"), mean with std error bars
  state_timeline.png     with logdir/: NORMAL/PRESSURE over time, one row per
                         scheduler log (eval/results/logs/<date>/*.log, newest
                         12), from its "transition t_ms=... state=..." lines
"""
import csv
import glob
import os
import re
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
        r["jain"] = float(r["jain"]) if r.get("jain") else None
    return rows


def mean_std(vals):
    n = len(vals)
    if n == 0:
        return 0.0, 0.0
    m = sum(vals) / n
    var = sum((v - m) ** 2 for v in vals) / n
    return m, var ** 0.5


def latency_series(rows, percept_tag=""):
    """{workload: {label: [p95, ...]}} for the scheduler comparison.

    Untagged rows of every scheduler, except that percept rows come from
    percept_tag (the shipped configuration when the untagged rows were run with
    older defaults). EEVDF rows tagged "cg" (probe in its own cgroup) appear as
    "eevdf-cg". Workloads without a percept row are left out.
    """
    series = defaultdict(lambda: defaultdict(list))
    for r in rows:
        if r["sched"] == "percept":
            if r["tag"] != percept_tag:
                continue
            label = "percept"
        elif r["sched"] == "eevdf" and r["tag"] == "cg":
            label = "eevdf-cg"
        elif not r["tag"]:
            label = r["sched"]
        else:
            continue
        series[r["workload"]][label].append(r["p95"])
    return {w: dict(sorted(s.items())) for w, s in sorted(series.items()) if "percept" in s}


def plot_latency(rows, outdir, percept_tag=""):
    series = latency_series(rows, percept_tag)
    if not series:
        return None
    fig, axes = plt.subplots(1, len(series), figsize=(4 * len(series), 4), squeeze=False)
    for ax, (w, by_label) in zip(axes[0], series.items()):
        ax.boxplot(list(by_label.values()), labels=list(by_label))
        ax.set_title(w)
        ax.set_ylabel("foreground p95 wait (us)")
        ax.set_yscale("log")
        ax.tick_params(axis="x", labelrotation=30)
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


TRANSITION_RE = re.compile(r"^transition t_ms=([0-9.]+) state=(NORMAL|PRESSURE)")
MAX_TIMELINE_ROWS = 12


def load_transitions(path):
    """[(t_ms, state)] from one scheduler log; state 1 = PRESSURE."""
    out = []
    with open(path) as f:
        for line in f:
            m = TRANSITION_RE.match(line)
            if m:
                out.append((float(m.group(1)), 1 if m.group(2) == "PRESSURE" else 0))
    return out


def plot_timeline(logdir, outdir):
    logs = sorted(glob.glob(os.path.join(logdir, "*.log")), key=os.path.getmtime, reverse=True)
    logs = logs[:MAX_TIMELINE_ROWS]
    if not logs:
        return None
    fig, axes = plt.subplots(len(logs), 1, figsize=(8, 1.2 * len(logs) + 0.8), sharex=True, squeeze=False)
    trs = [load_transitions(path) for path in logs]
    # One shared end time: a run with a single early transition stays in that
    # state for the rest of the run, so its line must span the full axis.
    end = max([t for tr in trs for t, _ in tr] + [1.0]) * 1.05
    for ax, path, tr in zip(axes[:, 0], logs, trs):
        xs = [0.0] + [t for t, _ in tr]
        ys = [0] + [s for _, s in tr]
        ax.step(xs + [end], ys + [ys[-1]], where="post")
        ax.set_ylim(-0.2, 1.2)
        ax.set_yticks([0, 1])
        ax.set_yticklabels(["NORMAL", "PRESSURE"], fontsize=7)
        ax.set_ylabel(os.path.splitext(os.path.basename(path))[0], rotation=0, ha="right", fontsize=7)
        ax.text(0.99, 0.8, "%d transitions" % len(tr), transform=ax.transAxes, ha="right", fontsize=7)
    axes[-1, 0].set_xlabel("time since scheduler attach (ms)")
    fig.tight_layout()
    out = os.path.join(outdir, "state_timeline.png")
    fig.savefig(out, dpi=120)
    plt.close(fig)
    return out


def main():
    if len(sys.argv) not in (3, 4):
        print(__doc__)
        sys.exit(2)
    rows = load(sys.argv[1])
    os.makedirs(sys.argv[2], exist_ok=True)
    made = []
    out = plot_latency(rows, sys.argv[2], os.environ.get("PLOT_PERCEPT_TAG", ""))
    if out:
        made.append(out)
    made += plot_tradeoffs(rows, sys.argv[2])
    if len(sys.argv) == 4:
        out = plot_timeline(sys.argv[3], sys.argv[2])
        if out:
            made.append(out)
    for m in made:
        print(m)


if __name__ == "__main__":
    main()

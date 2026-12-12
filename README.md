# scx_percept

A `sched_ext` scheduler for a Linux desktop, written for Graduate Operating Systems (CSE 506 - Fall 2026).
A userspace daemon reads which window is focused and which processes are
playing audio, and marks those process trees perceptible. The BPF scheduler is
close to fair until perceptible tasks are measurably waiting, and then gives
them a strict queue and holds background work to a CPU budget.

The final report is `report/report.tex` (build it with `make -C report`).

## Requirements

- A kernel with `CONFIG_SCHED_CLASS_EXT=y`. Developed on Ubuntu 24.04 with
  kernel 7.0.0-43-generic, x86_64.
- `bpftool`, and the packages `scripts/setup.sh` installs with apt: clang,
  llvm, libelf, zlib, jansson, bpftrace, stress-ng, python3-matplotlib.
- For the focus signal: GNOME Shell on Wayland. For the audio signal: PipeWire
  (`pw-dump`). The scheduler runs without either, see `--no-focus`.

## Setup and build

```
scripts/setup.sh     # apt packages, clones scx (headers) and libbpf v1.7.0 into third_party/
make                 # build/scx_percept and build/fg_probe
make test            # native unit tests, no root needed
```

`setup.sh` asks for sudo once for apt. The scx commit the code was built
against is in `scripts/SCX_COMMIT`.

Focus signal (optional): copy `spike/focus-dbus@cse506` to
`~/.local/share/gnome-shell/extensions/`, log out and in, then run
`gnome-extensions enable focus-dbus@cse506`.

## Run

```
build/scx_percept --dry-run        # no BPF loaded: prints the focused PID and the perceptible set
sudo build/scx_percept             # load the scheduler; Ctrl-C unloads it and returns every task to EEVDF
cat /sys/kernel/sched_ext/state    # "enabled" while it is loaded
```

It prints one stats line per second and one `transition` line per change
between NORMAL and PRESSURE. `build/scx_percept --help` lists the tuning flags.

## Reproduce the results

Everything under `eval/` runs as root, because bpftrace and loading a scheduler
need it. `eval/README.md` describes the scripts and the CSV columns.

One 30 s comparison on the saturated workload (the first block of Table 1):

```
sudo eval/run.sh eevdf   eval/workloads/stress.sh 1
sudo eval/run.sh percept eval/workloads/stress.sh 1
```

Each call appends one row to `eval/results/<date>.csv`. Expect a p99 of a few
milliseconds under EEVDF and about 33 microseconds under scx_percept.

The full matrix in the report (79 configurations, ten rounds, about 8 hours,
machine otherwise idle):

```
sudo ROUNDS=10 MAX_HOURS=10 scripts/run_gates.sh night
python3 eval/night_summary.py eval/results/<date>-night.csv eval/results/<date>-night-env.csv
```

The other runs in the report:

```
sudo scripts/run_gates.sh chrome2      # Chrome frame times
sudo NIGHT_MATRIX=eval/frame_matrix.txt NIGHT_LABEL=$(date +%F)-frame ROUNDS=3 MAX_HOURS=1 scripts/run_gates.sh night   # slice follow-up
```

The CSV files the report's numbers come from are in `eval/results/`. The night
run is `2026-12-11-night.csv`, and the summary script above prints the medians
and ranges from it without rerunning anything.

## Layout

| Path | Contents |
|---|---|
| `src/scx_percept.bpf.c` | the BPF scheduler |
| `src/scx_percept.c` | loader and daemon main loop |
| `src/detector.h`, `budget.h`, `guard.h` | policy arithmetic, compiled into BPF and into the unit tests |
| `src/signals.c`, `proctree.c`, `classmap.c` | focus and audio polling, process tree walk, class map writer |
| `tests/` | unit tests |
| `eval/` | probe, workloads, baselines, measurement and plotting scripts, results |
| `spike/focus-dbus@cse506` | GNOME Shell extension that exports the focused PID |
| `report/` | final report source and figures |

## Acknowledgements

The code in `src/`, `tests/` and `eval/` was written for this project. It builds against the common headers and
`vmlinux.h` from the [sched-ext/scx](https://github.com/sched-ext/scx)
repository and links libbpf v1.7.0. The kernel's `scx_simple` and `scx_qmap`
examples were used as reference for the callback structure. AI tools (Claude
Code) were used for coding, testing and editing, as the course permits.

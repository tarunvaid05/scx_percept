# Evaluation harness

Everything here runs as root (bpftrace needs it; so does loading a scheduler).

```
make                                       # builds build/fg_probe too
sudo eval/run.sh eevdf   eval/workloads/stress.sh 3
sudo eval/run.sh nice19  eval/workloads/stress.sh 3
sudo eval/run.sh percept eval/workloads/stress.sh 3
sudo eval/run.sh bpfland eval/workloads/stress.sh 3   # needs scx_bpfland, see below
```

Each run: start `build/fg_probe` (sleep 1 ms, work 100 us), start the
scheduler (`percept` marks the probe PERCEPTIBLE), start the workload, trace
the probe's wakeup-to-switch latency for `DURATION` s (default 30), then
append one row to `eval/results/<date>.csv`:

```
sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,jain,tag
```

- `p50/p95/p99` in microseconds, `fg_n` = samples.
- `bg_throughput`: stress-ng bogo-ops/s, or loop iterations for
  `build_loop.sh` / `agent_loop.sh`.
- `transitions`: NORMAL/PRESSURE transitions reported by scx_percept (0 for others).
- The scheduler's own `p95_us` (stats line) is a histogram bucket lower bound,
  quantised to 0/100/250/500/1000/2000/4000/8000 us; the CSV `p95` comes from
  bpftrace samples and is exact. PRESSURE is entered when that bucket lower
  bound is `>= t_hi`, so a `--t-hi-us` between two bounds acts like the upper
  one (3000 behaves as 4000: the 2000 bucket never reaches it).
- `xruns`: PipeWire xrun delta from `pw-top` (0 when nothing is playing).
- `jain`: Jain's fairness index over per-tree throughput (`fair.sh` only, else empty).
- `SCX_PERCEPT_ARGS="--t-hi-us 1000"` passes tuning flags; `TAG=...` labels rows.

Each run's scheduler stdout is kept under
`eval/results/logs/<date>/<sched>_<workload>_<run>[_<tag>].log`: the
once-a-second `state=... p95_us=...` stats line plus one
`transition t_ms=<ms since attach> state=<NORMAL|PRESSURE>` line per state
change (from a 256-entry ring in BPF; `transition lost=N` reports overflow).

Plots: `python3 eval/plot.py eval/results/<date>.csv figs/ [eval/results/logs/<date>/]`
makes `latency_by_sched.png`, `tradeoff_<param>.png` per swept parameter and,
with the log directory, `state_timeline.png` (NORMAL/PRESSURE over time, newest
12 logs).
`latency_by_sched.png` uses untagged rows; `PLOT_PERCEPT_TAG=nlo50-b75` takes
the percept rows from that tag instead (the night matrix ran the shipped
defaults under that tag), and EEVDF rows tagged `cg` appear as `eevdf-cg`.

Workloads: `stress.sh` (2x nproc stress-ng), `build_loop.sh` (parallel cc of
`src/*.c`), `agent_loop.sh` (bursts of short grep/sort processes), `fair.sh`
(`TREES`, default 4, independent stress-ng trees; per-tree bogo-ops/s feed the
`jain` column).

## Chrome frame time

`eval/chrome/anim.html` animates 200 canvas rectangles and records each
`requestAnimationFrame` interval; `eval/chrome/frames.py` drives it over the
DevTools protocol (stdlib websocket client, no extra packages) and writes
`label,p50,p95,p99,n,long_frames` (ms; `long_frames` = intervals above 33.3 ms).
`eval/run_chrome.sh SCHED RUNS` (root, via `sudo` from the desktop session)
launches Chrome as the desktop user, marks its process tree perceptible under
`percept`, runs the stress workload and appends to
`eval/results/<date>-frames.csv`:

```
sudo eval/run_chrome.sh eevdf 3
sudo eval/run_chrome.sh percept 3
```

Smoke test without root (headless Chrome, ~60 Hz virtual vsync):

```
google-chrome --headless=new --remote-debugging-port=9333 --user-data-dir=/tmp/cp \
  file://$PWD/eval/chrome/anim.html &
python3 eval/chrome/frames.py --port 9333 --duration 3 --out /tmp/f.csv --label smoke
```

## scx_bpfland baseline

Needs the Rust toolchain (no sudo) and clang >= 19 (`bpf_addr_space_cast`;
Ubuntu 24.04 ships clang 18 as `clang`, so install clang-19 with sudo):

```
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal
source ~/.cargo/env
sudo apt install -y clang-19 llvm-19
cd third_party/scx && BPF_CLANG=clang-19 cargo build --release -p scx_bpfland
```

`eval/baselines.sh` looks for `third_party/scx/target/release/scx_bpfland`
(override with `BPFLAND=/path`).

## Quick check of the tracer

```
sudo bpftrace eval/trace_latency.bt $$ | head -5          # L <ns> lines
sudo timeout 5 bpftrace eval/trace_latency.bt $$ | python3 eval/percentiles.py $$
```

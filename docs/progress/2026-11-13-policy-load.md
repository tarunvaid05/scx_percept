# 2026-11-13: first load of the full policy (Tasks 3-8 + fix pass)

Command: `sudo bash scripts/load_once.sh 30 --trace` on kernel 7.0.0-43-generic, HEAD a67f660.
Evidence directory: `build/load-20261113-104122/` (untracked; build/ is gitignored).

## Result

- BPF verifier accepted every program, including the paths flagged as unproven in the
  2026-11-05 fix pass (`can_run_here`, `is_migration_disabled`, `ops.exit_task`, `SCX_OPS_ENQ_LAST`).
- `/sys/kernel/sched_ext/state` = `enabled`, `root/ops` = `percept`, `enable_seq` = 1 during the run;
  `disabled` after. Exit line: `EXIT: unregistered from user space` (clean SIGINT shutdown at 30 s).
- Idle desktop stayed in NORMAL for the full 30 s (`transitions=0`), p95 perceptible wait
  0-500 us, `classmap_err=0`, `budget_deferred=0`.

## Stats line at exit

```
state=NORMAL p95_us=0 enq_percept=3695 enq_bg=1132 transitions=0 guard_flagged=2 budget_deferred=0 classmap_err=0
```

## Trace

`4845` enqueue lines in 30 s; `cls=1` (perceptible) 3708, `cls=0` (background) 1137.
First three:

```
          <idle>-0       [003] d.s61  1786.687528: bpf_trace_printk: scx_percept enqueue pid=317 cls=1
          <idle>-0       [001] d.s61  1786.688502: bpf_trace_printk: scx_percept enqueue pid=40387 cls=1
          <idle>-0       [002] dNs51  1786.693498: bpf_trace_printk: scx_percept enqueue pid=31 cls=1
```

## Observation to follow up

`guard_flagged=2` with no `--mark-pid`: two always-perceptible tasks (kthread or INFRA comm) ran
8 consecutive exhausted slices and were flagged CPU-bound. Expected under the guard's semantics;
identify which tasks during the Task 8 gate.

# 2026-11-13: Task 9 gate (eval harness end to end under PRESSURE)

Command: `sudo eval/run.sh percept eval/workloads/stress.sh 1` (24 stress-ng workers on 12 threads, 30 s).
Row appended to `eval/results/2026-11-13.csv` (gitignored):

```
sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,tag
percept,stress,1,2.5,31.2,336.0,22176,5264.48,51,0,
```

- fg_probe wake-to-run latency (us): p50 2.5, p95 31.2, p99 336.0 over 22176 samples (>= MIN_N 100).
- `transitions=51`: detector entered/left PRESSURE ~25 times in 30 s. Gate passes (> 0), but the
  rate suggests the exit hysteresis (n_lo=20 windows = 200 ms) is short for a saturating workload;
  candidate for the Task 10 sweep (`n-lo`, `t-lo-us`).
- xruns 0 (PipeWire reachable via SUDO_UID).
- No baseline row yet: `eval/baselines.sh` (eevdf, nice19, bpfland) still to run for the comparison.

# 2026-11-13: eevdf baseline (same workload, no scheduler loaded)

Command: `sudo eval/run.sh eevdf eval/workloads/stress.sh 1`.

```
eevdf,stress,1,2.4,4078.1,7026.3,15051,12930.20,0,0,
```

| sched   | p50 us | p95 us | p99 us | fg_n  | bg bogo-ops |
|---------|--------|--------|--------|-------|-------------|
| eevdf   | 2.4    | 4078.1 | 7026.3 | 15051 | 12930.20    |
| percept | 2.5    | 31.2   | 336.0  | 22176 | 5264.48     |

- Perceptible probe p95 wake-to-run: 4.08 ms under EEVDF vs 31 us under scx_percept (about 130x);
  p99 7.0 ms vs 0.34 ms. p50 identical (an idle-CPU wakeup is fast under both).
- Background throughput under scx_percept is 41 % of EEVDF's: the 25 % PRESSURE budget plus the
  perceptible probe's own CPU. This is the intended trade; the sweep quantifies where it sits.
- fg_n higher under percept (22176 vs 15051): the probe wakes more often when it is not delayed.

# 2026-11-13: Task 10 gate (t-hi-us sweep, 5 runs per value)

Command: `sudo RUNS=5 eval/sweep.sh t-hi-us 500 1000 2000 4000` (stress.sh, 24 workers, 30 s each).
All 20 rows landed; full CSV committed as `docs/progress/2026-11-13-results.csv`.
Plots: `docs/progress/figs/latency_by_sched.png`, `docs/progress/figs/tradeoff_t-hi-us.png`
(`python3 eval/plot.py eval/results/2026-11-13.csv docs/progress/figs/`).

| t_hi (us) | p95 us (mean +- sd) | p99 us (mean +- sd) | bg bogo-ops (mean +- sd) | transitions / 30 s |
|-----------|---------------------|---------------------|--------------------------|--------------------|
| 500       | 31.3 +- 0.2         | 837 +- 554          | 5243 +- 67               | 87.8               |
| 1000      | 31.6 +- 0.2         | 726 +- 121          | 5389 +- 155              | 74.6               |
| 2000      | 31.9 +- 0.5         | 835 +- 396          | 5614 +- 172              | 67.0               |
| 4000      | 32.9 +- 0.6         | 2041 +- 530         | 5622 +- 93               | 76.6               |

- Gate passes: sweep ran end to end, every value loaded, ran, and unloaded cleanly, tradeoff plot produced.
- p95 is flat (31-33 us) across an 8x range of t_hi: once PRESSURE engages, the strict perceptible queue
  bounds the probe's wait regardless of the trigger threshold. p95 alone does not discriminate t_hi.
- p99 is where t_hi shows: 4000 us doubles the tail (2.0 ms vs 0.7-0.8 ms) because the detector
  waits longer before entering PRESSURE after each exit. 1000 us has the tightest p99 and smallest spread.
- Background throughput moves only 7 % (5243 -> 5622) over the same range: the budget (25 %), not t_hi,
  sets the background share. Lowering t_hi is cheap.
- Transitions stay at 2-3 per second for every value; t_hi does not fix the flapping noted at the
  Task 9 gate. Next sweep: `n-lo` (exit hysteresis) and `t-lo-us`.
- Candidate default change: t_hi 2000 -> 1000 us (same p95, better p99, -4 % bg throughput). Not applied
  yet; decide after the n-lo sweep since the two interact.

# 2026-11-13: progress-report screenshot (Task 2 step 3)

`docs/progress/2026-11-13-callback.png`. Left: `sudo timeout -s INT 30 ./build/scx_percept --verbose --trace`
(libbpf load log, per-second stats line). Right: `/sys/kernel/sched_ext/root/ops` = `percept` and eight
`bpf_trace_printk: scx_percept enqueue pid=... cls=...` lines from `ops.enqueue` via trace_pipe.

Observation: one NORMAL -> PRESSURE -> NORMAL cycle on an otherwise idle desktop (enq_bg jumped 55 -> 1212
in one second, `budget_deferred=3827`), coinciding with the screenshot tool / shell burst. Stats line showed
`p95_us=0` while in PRESSURE: the printed p95 is the current window's snapshot, not the value that triggered
entry. Follow-up: print the triggering p95 or a max-since-last-print.

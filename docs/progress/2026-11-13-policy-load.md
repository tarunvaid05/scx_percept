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

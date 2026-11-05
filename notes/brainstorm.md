# Brainstorm notes (2026-10-27)

## Motivation
Desktop lag from Chrome (35 procs, one renderer ~50% CPU) running alongside Claude Code
sessions (node + bursts of short-lived children). Want a scheduler usable daily that protects
foreground responsiveness and lets agent tooling / background tabs soak leftover CPU.

Caveat: 1.4 GiB free of 15 GiB at check time. Some lag may be memory pressure. Evaluation must
deliberately create CPU contention.

## Idea 1: Focus-aware scheduler (recommended)
- Tiers: FOCUS / REST. Daemon tracks active window (X11 `_NET_ACTIVE_WINDOW` or `xdotool`),
  walks PID tree, marks PIDs in BPF map. Chrome: map visible tab to renderer PID via DevTools
  protocol (`Target.getTargets`, `SystemInfo.getProcessInfo`).
- FOCUS: high-priority DSQ, ~1 ms slice, wakeup preemption. REST: shared DSQ, ~20 ms slice.
- Novelty: intent signal from WM instead of inferred interactivity (bpfland/lavd/flash).
- Eval: Claude Code build/tests + 20 tabs with video. Metrics: input-to-paint latency in focused
  app, sched latency of focused PIDs (perf sched / bpftrace), background build slowdown.
  Baselines: EEVDF, scx_bpfland.
- Risk: focus-switch daemon latency; Wayland active-window access varies.

## Idea 2: Agent-aware batching (fallback)
- Process trees rooted at agent CLI (comm match or dedicated cgroup) = BATCH.
- BATCH: confined to core subset, inherit parent deadline on fork, long slices, no wakeup
  preemption of non-BATCH. Tree-level fairness across agents.
- Eval: 2-3 agent sessions + Chrome video. Metrics: frame drops, terminal input latency,
  agent throughput, Jain fairness per tree. Baselines: EEVDF, nice 19, scx_layered cgroup.
- Risk: cgroup confinement alone overlaps scx_layered; tree fairness + deadline inheritance is
  the differentiator.

## Idea 3: Chrome tab-aware scheduling (cool extension to idea 1)
- Per-renderer priority from tab state (visible/audible/background) via DevTools.
- Background renderers: throttled tier with CPU budget (token bucket in ops.tick).
- Eval: 30 tabs mixed. Metrics: foreground frame time, scroll jank, background CPU share.
- Risk: Chrome internals shift; narrow scope.

## Existing schedulers to extend
Kernel tree `tools/sched_ext/` (C): scx_simple (skeleton), scx_flatcg (cgroup fairness, idea 2),
scx_nest (core confinement), scx_qmap (multi-queue/tick/timer demo), scx_userland (daemon pattern).

sched-ext/scx (Rust): scx_bpfland (main baseline, extend heuristic with focus signal),
scx_flash (EDF latency weight; add focus bonus), scx_lavd (cite), scx_layered (idea 2 baseline),
scx_cosmos (cite; --gpu hint precedent), scx_rustland (prototype policy in userspace), scx_cake (check).

Gap/thesis: existing schedulers infer interactivity; none consume window-focus or browser tab
state as input.

## Env
Ubuntu 24.04.4, kernel 7.0.0-38, CONFIG_SCHED_CLASS_EXT=y, BTF on, sched_ext state disabled.
i5-10400 6c/12t, 15 GiB, ext4. Have bpftool; need clang, libbpf, scx tools.

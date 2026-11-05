# Perceptibility-Aware sched_ext Scheduler — Design

Date: 2026-10-28. Course: CSE 506 Fall 2026 project (see `README.md`). Individual project.

## Intent

Build a sched_ext scheduler that protects what the user can *perceive* (focused window,
anything producing audio, visible browser tabs) from CPU contention caused by background work
(coding-agent CLIs such as Claude Code and their child processes, hidden browser tabs, builds),
and that only intervenes when perceptible tasks are measurably starving.

Why: on the author's desktop (i5-10400, 6c/12t, Ubuntu 24.04, GNOME Wayland), Chrome with many
tabs plus one or more Claude Code sessions causes visible lag in the foreground app. Existing
sched_ext interactive schedulers (scx_bpfland, scx_lavd, scx_flash) infer interactivity from CPU
behavior (voluntary context-switch rate, slice usage). None consume explicit user-perception
signals from userspace. That gap is the project's thesis.

## Goals

1. Measurable reduction in foreground tail latency (runqueue wait, input-to-paint) under CPU
   contention, versus EEVDF and scx_bpfland.
2. Zero audio underruns for audio-producing processes under the same contention.
3. Bounded cost: background throughput loss only during detected pressure windows, near zero
   otherwise.
4. Usable daily by the author.
5. Satisfy course rubric: own policy, sched_ext implementation, baseline comparison, analysis.

## Non-goals

- Replacing EEVDF for servers or general workloads. Desktop single-user only.
- Perfect Chrome tab-to-renderer mapping. Stretch goal (see below).
- Power/frequency management.
- NUMA awareness. Single socket.

## Anti-goals (would make this a failure even if it "works")

- Deadlock or hang caused by starving a background process the foreground depends on
  (priority inversion). Policy must throttle, never fully stop, background tasks.
- Audible glitches in music/video while scheduler is loaded.
- Flapping between states causing periodic stutter.
- A scheduler that is just a cgroup static-priority config (scx_layered already does that).

## Constraints

- Kernel 7.0.0-38-generic, `CONFIG_SCHED_CLASS_EXT=y`, BTF available. sched_ext currently
  `disabled` (nothing attached).
- GNOME Shell 46 on Wayland. `org.gnome.Shell.Eval` and `org.gnome.Shell.Introspect` denied.
  Focus must come from a custom Shell extension exposing D-Bus (spike exists at
  `spike/focus-dbus@cse506`, untested until session restart).
- Audio: PipeWire with PulseAudio compat. `pw-dump` / `pactl list sink-inputs` expose
  `application.process.id` per stream.
- Chrome 155 stable. No `chrome.processes` API. Renderers identifiable by
  `--type=renderer --renderer-client-id=N` in cmdline; no documented join to tab id.
- Toolchain not yet installed: `clang`, `libbpf-dev`, `texlive`. Needs sudo (user runs).
- Ubuntu `linux-headers-7.0.0-38` ships only `tools/sched_ext/{Kconfig,Makefile}`, no
  `include/scx/` common headers. Get them from the `sched-ext/scx` repo (`scheds/include/scx/`)
  or upstream 7.0 source. `scx_bpfland` baseline needs Rust + meson build from that repo unless
  a distro package exists.
- `kernel.unprivileged_bpf_disabled=2`: daemon runs as root and must be given the user's
  `DBUS_SESSION_BUS_ADDRESS` (and `XDG_RUNTIME_DIR` for PipeWire) to read focus/audio signals.
- Deliverables in LaTeX, USENIX template (`proposal/usenix2019_v3.sty`), OSDI '27 format.
- Dates: proposal Oct 30, progress report (needs callback screenshot) Nov 13, demo + report
  Dec 11, all 2026.

## Design (decided)

### Components

1. **BPF scheduler** (`scx_percept.bpf.c`, C, libbpf + scx common headers). Owns policy.
2. **Userspace loader + daemon** (`scx_percept.c` or Rust; author's call: C first, matches
   kernel-tree examples). Loads BPF, runs signal collectors, writes PID classification into a
   BPF hash map, reads stats.
3. **Signal collectors** (in daemon or small helper scripts):
   - Focus: subscribe to `org.cse506.Focus.FocusChanged` D-Bus signal from GNOME extension;
     expand focused PID to its process tree (children via `/proc/*/stat` ppid walk).
   - Audio: poll `pw-dump` (or PipeWire native API) every ~500 ms; collect PIDs of nodes with
     `media.class = Stream/Output/Audio` in `running` state.
   - Chrome (stretch): map visible tab to renderer PID; see below.

### Classification

Each task is `PERCEPTIBLE` or `BACKGROUND`.
- `PERCEPTIBLE` = focused window PID tree ∪ audio process trees ∪ (stretch) visible Chrome
  renderers ∪ INFRA ∪ kernel threads ∪ the daemon itself.
- **Audio expands to the owning process tree**, not the single stream PID. Reason (verified):
  Chrome's PipeWire stream belongs to `--utility-sub-type=audio.mojom.AudioService`; the
  renderer that decodes is a sibling. Protecting only the stream PID would glitch music from an
  unfocused Chrome. Cost: any playing tab makes all of Chrome perceptible unless the tab-mapping
  stretch lands.
- **INFRA** = static allow-list of session infrastructure that nothing else would classify:
  `pipewire`, `pipewire-pulse`, `wireplumber`, `gnome-shell`, `Xwayland`, `dbus-daemon`,
  `dbus-broker`, `mutter-x11-frames`. Matched by comm at `ops.init_task` and on daemon start.
  Verified all run `SCHED_OTHER` nice 0 (rtkit grants RT only to gnome-shell's KMS thread), so
  without this list PRESSURE would throttle the audio server and compositor. The eval ablates
  this list so the audio result is attributed honestly (see Evaluation).
- Everything else is `BACKGROUND`. New tasks inherit parent's class at fork (BPF
  `ops.init_task` looks up parent).
- **CPU-bound guard (added 2026-11-04).** Tree inheritance loophole: `make -j12` in the focused
  terminal marks twelve compilers PERCEPTIBLE, self-contending the class and triggering useless
  PRESSURE. Rule: per-task counter in `ops.stopping`; if a PERCEPTIBLE task exhausts its full
  slice 8 times consecutively, set `cpu_bound` flag. Flagged task keeps PERCEPTIBLE membership
  (exempt from budget/throttle, never starved) but: no weight boost, dispatched via
  `DSQ_SHARED` even in PRESSURE, and its runqueue waits are excluded from the pressure
  histogram. Any voluntary sleep (`ops.stopping` with `runnable=false` before slice end) resets
  counter and clears flag. Threshold 8 is a tunable for sweeps.
- Map: `BPF_MAP_TYPE_HASH` keyed by tgid, value = class + timestamp. Daemon rewrites on change;
  BPF treats entries older than 5 s as stale (fallback to BACKGROUND) to survive daemon death.

### Dispatch (state-dependent; this is the core of the design)

Reviewer finding: if PERCEPTIBLE always has strict priority plus wakeup preemption, perceptible
runqueue wait can never approach 2 ms on a 12-thread box, the pressure detector never fires, and
the threshold sweeps are flat. So NORMAL must be near-fair and PRESSURE must be where the
protection lives.

- Two DSQs exist: `DSQ_SHARED` and `DSQ_PERCEPT`.
- **NORMAL state** (near-fair): all tasks go to `DSQ_SHARED`, vruntime-ordered. PERCEPTIBLE
  tasks get a weight boost (default 4×, i.e. vruntime advances 4× slower) and a 1 ms slice;
  BACKGROUND gets 10 ms slice. No strict drain, no wakeup preemption. Background work runs at
  essentially fair share. Perceptible wait *can* grow here, which is what the detector observes.
- **PRESSURE state**: PERCEPTIBLE tasks go to `DSQ_PERCEPT`; `ops.dispatch` drains it first.
  PERCEPTIBLE wakeups kick an idle CPU (`SCX_KICK_IDLE`) or preempt a BACKGROUND task
  (`SCX_KICK_PREEMPT`). BACKGROUND slice 20 ms, dispatch gated by token-bucket budget + progress
  floor (below).
- `ops.select_cpu`: `scx_bpf_select_cpu_dfl` in both states.
- Transition is a global flag read in `ops.enqueue`/`ops.dispatch`; tasks already queued in
  `DSQ_SHARED` at transition time finish their slice, then re-enqueue under new rules.

### Pressure state machine

- Per-task on `ops.enqueue` store timestamp; on `ops.running` compute wait = now − enqueue.
  Keep running p95 estimate (histogram, 8 buckets) of PERCEPTIBLE waits per 10 ms window.
- `NORMAL → PRESSURE` when PERCEPTIBLE p95 wait > `T_hi` (default 2 ms) for `N_hi` (default 3)
  consecutive windows.
- `PRESSURE → NORMAL` when p95 wait < `T_lo` (default 0.5 ms) for `N_lo` (default 20) windows.
  Asymmetric hysteresis prevents flapping.
- In PRESSURE: BACKGROUND gets a token-bucket CPU budget, default 25% of total CPU capacity
  (3 of 12 threads equivalent), refilled per tick in `ops.tick`. When bucket empty, BACKGROUND
  tasks stay queued but are *never* stopped indefinitely: a floor of 1 dispatch per 50 ms per
  task guarantees progress and breaks priority inversion.
- All thresholds exposed as daemon flags for evaluation sweeps.

### Chrome tab mapping (stretch, builder may drop)

Candidate routes, in order of preference; builder tries each, keeps first that works:
1. Chrome extension (`chrome.tabs.onActivated`, `tabs.query({audible:true})`) + native
   messaging host that forwards tab ids to daemon; join to PID via `chrome.processes` if on a
   channel that has it; else
2. DevTools protocol (`--remote-debugging-port`) `Target.getTargets` + heuristic PID join by
   correlating renderer CPU bursts with visible-tab activity; else
3. Drop: treat all Chrome renderers as one group; focus + audio signals still apply to Chrome
   as a whole. Report this as a limitation.

## Evaluation (decided)

- **Primary scenario** (works without the Chrome stretch): foreground = focused Chrome tab
  (editor or scroll benchmark) or a terminal, with music playing from an unfocused player;
  background = scripted Claude Code (`claude -p`) build/test loops and/or `stress-ng --cpu N`.
  Note: Claude Code under tmux is reparented to `systemd --user`, so it is *not* in the focused
  terminal's tree and correctly lands in BACKGROUND.
- **Secondary scenario** (only if tab mapping lands): foreground tab vs 20–30 hidden tabs with
  1–2 heavy JS pages. Without mapping, foreground and contention share a class and this
  scenario shows nothing; it is dropped from the eval and reported as a limitation.
- **Ablation**: run primary scenario with INFRA allow-list disabled, to separate how much of the
  audio result comes from the allow-list vs from the pressure policy.
- **Metrics**:
  - Runqueue wait of PERCEPTIBLE tasks: bpftrace `sched:sched_wakeup` → `sched:sched_switch`,
    report p50/p95/p99.
  - Input-to-paint / frame time: Chrome DevTools `Tracing` or `--enable-benchmarking` frame
    stats; fallback `glmark2`/`vkmark` frame-time if Chrome tooling is painful.
  - Audio: PipeWire xrun count (`pw-top`).
  - Cost: background job wall time (build loop seconds, `stress-ng` bogo-ops).
  - Fairness within BACKGROUND: CPU share per process tree (Jain's index).
- **Baselines**: EEVDF default; EEVDF + `nice 19` on background; scx_bpfland.
- **Sweeps**: `T_hi`, budget %, hysteresis `N_lo` — show trade-off curves (foreground latency
  vs background throughput). This is the analytical core of the final report.
- Each config ≥ 5 runs, report mean and stdev or box plots.

## Milestones

- Oct 30: proposal (this design condensed to <2 pages).
- Nov 1–7: toolchain install, `scx_simple`-based skeleton with two DSQs and PID map, debug
  print from callback (screenshot for progress report). Focus extension verified.
- Nov 8–13: audio collector, pressure state machine v1, first bpftrace measurements. Progress
  report.
- Nov 14–30: budget/floor, hysteresis tuning, full eval harness, Chrome stretch attempt.
- Dec 1–11: sweeps, plots, demo video, final report.

## Left to the builder

- C vs Rust for userspace. Default C.
- Exact histogram bucket boundaries and p95 estimator.
- Whether to use `scx_bpf_dsq_insert_vtime` or plain FIFO within class (default vtime).
- Chrome mapping route (see stretch section).
- Eval harness language (shell + Python plotting default).

## Decisions made at builder-check (author may override)

1. NORMAL is near-fair with weight boost only; PRESSURE carries strict priority, preemption,
   budget. Alternative rejected: always-strict with a detector on slice-runtime inflation
   (SMT/cache interference), which is a different and harder-to-measure thesis.
2. Audio signal expands to process tree; primary eval is foreground-vs-agent/stress, not
   Chrome-vs-Chrome, until tab mapping exists.
3. Static INFRA allow-list accepted, with ablation in eval.

## Open risks

- GNOME extension not yet loaded (needs logout/login). If `global.display.focus_window.get_pid()`
  misbehaves on Wayland for XWayland clients, fall back to `wm_class` → process name match.
- Lag in daemon updates (focus change → map write) ~tens of ms; acceptable.
- Memory pressure (RAM was 1.4 GiB free at probe time) can masquerade as scheduler lag;
  eval must hold memory headroom constant.

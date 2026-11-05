# scx_percept Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A sched_ext scheduler that classifies tasks PERCEPTIBLE/BACKGROUND from userspace perception signals (focus, audio, static infra list) and throttles BACKGROUND only while PERCEPTIBLE tasks are measurably starving.

**Architecture:** One BPF object (`scx_percept.bpf.c`) owns policy: class map, two DSQs, NORMAL/PRESSURE state machine, token-bucket budget, CPU-bound guard. One C userspace binary (`scx_percept`) loads it, polls focus (gdbus) and audio (pw-dump) every 100 ms / 500 ms, expands PIDs to process trees, writes the class map, and prints stats. Evaluation is bash + bpftrace + Python, separate from the scheduler.

**Tech Stack:** C, libbpf 1.3, clang 18, bpftool, scx common headers (vendored clone of sched-ext/scx), jansson (JSON), bpftrace, stress-ng, Python 3 + matplotlib for plots.

**Spec:** `docs/superpowers/specs/2026-10-28-perceptibility-scheduler-design.md`

## Global Constraints

- Kernel 7.0.0-38-generic, `CONFIG_SCHED_CLASS_EXT=y`, BTF at `/sys/kernel/btf/vmlinux`.
- Ubuntu headers lack `include/scx/`; use `third_party/scx/scheds/include/` from a clone of `https://github.com/sched-ext/scx` (gitignored; `scripts/setup.sh` fetches it).
- `kernel.unprivileged_bpf_disabled=2`: scheduler binary runs as root. Signals need `DBUS_SESSION_BUS_ADDRESS` and `XDG_RUNTIME_DIR` from the user session; run as `sudo --preserve-env=DBUS_SESSION_BUS_ADDRESS,XDG_RUNTIME_DIR ./build/scx_percept`.
- **Loading any scheduler on this machine requires the user's explicit go in chat. Tasks marked GATE stop before loading.** Build, unit tests, and static checks never need permission.
- Defaults from spec: PERCEPTIBLE slice 1 ms, BACKGROUND slice 10 ms (NORMAL) / 20 ms (PRESSURE), weight boost 4×, `T_hi` 2 ms, `N_hi` 3, `T_lo` 0.5 ms, `N_lo` 20, window 10 ms, budget 25 %, floor 1 dispatch / 50 ms / task, map staleness 5 s, CPU-bound guard 8 consecutive full slices.
- INFRA comm list: `pipewire`, `pipewire-pulse`, `wireplumber`, `gnome-shell`, `Xwayland`, `dbus-daemon`, `dbus-broker`, `mutter-x11-frames`.
- Commit after every task. Commit messages: Conventional Commits.
- Chrome tab mapping is NOT in this plan (stretch; separate plan if time allows).

## Review Focus

1. Daemon dies or is SIGSTOPped: all map entries go stale after 5 s and every task must behave as BACKGROUND under NORMAL rules (fair). Pinned in Task 3 (`test_stale_entry_is_background`) and Task 6 (state must return to NORMAL when no fresh PERCEPTIBLE waits are observed).
2. Focused window PID exits mid-poll, or `/proc/<pid>` vanishes during tree walk: walker must skip, not crash or leave partial sets. Pinned in Task 4 (`test_walk_missing_pid`).
3. `pw-dump` output is empty, malformed, or the socket is unavailable as root: audio set becomes empty, scheduler keeps running. Pinned in Task 4 (`test_pwdump_parse_garbage`).
4. A PERCEPTIBLE task flagged CPU-bound must never be starved under PRESSURE budget exhaustion (it is exempt from the bucket). Pinned in Task 8 (`guard_flagged_task_still_dispatched` integration check).
5. State flapping: a wait pattern oscillating around `T_hi` must not produce more than one transition per `N_lo` windows. Pinned in Task 6 (`test_hysteresis_no_flap` on the userspace model of the detector).

---

## File Structure

```
scripts/setup.sh              apt packages, clone scx at pinned commit, generate vmlinux.h
Makefile                      bpf object, skeleton, userspace binary, tests
src/scx_percept.h             shared BPF/userspace: enums, structs, defaults (no includes beyond stdint)
src/scx_percept.bpf.c         policy: maps, DSQs, callbacks, detector, budget, guard
src/scx_percept.c             main(): args, load/attach, poll loop, stats print
src/detector.h / detector.c   pure-C model of the pressure state machine (same logic as BPF, unit-testable)
src/proctree.h / proctree.c   /proc walk: descendants(pid) -> pid list; comm(pid)
src/signals.h / signals.c     focus_poll() via gdbus, audio_poll() via pw-dump; parsers take strings
tests/test_detector.c         detector unit tests
tests/test_proctree.c         walker tests against /proc fixtures and live self-process
tests/test_signals.c          parser tests with fixture strings
tests/fixtures/pw-dump-*.json
eval/trace_latency.bt         bpftrace: wakeup->switch latency per class
eval/run.sh                   one experiment: scheduler X, workload Y, N runs -> CSV
eval/workloads/*.sh           stress-ng, build-loop, chrome-launch
eval/plot.py                  CSV -> figures
```

Decisions locked here: userspace is C (matches kernel-tree examples, one toolchain). Signals are polled by `popen` of `gdbus` and `pw-dump` rather than linking sd-bus/libpipewire: fewer deps, 100 ms focus latency acceptable per spec. The detector logic is written once in plain C (`detector.c`) with no BPF helpers, and the BPF side includes the same header so both compile from one source of truth (`detector.h` contains `static inline` functions operating on a `struct detector_state`).

---

### Task 1: Toolchain, scx headers, build skeleton

**Files:**
- Create: `scripts/setup.sh`, `Makefile`, `src/scx_percept.h`, `src/scx_percept.bpf.c`, `src/scx_percept.c`
- Modify: `.gitignore` (add `build/`, already present)

**Interfaces:**
- Produces: `make` → `build/scx_percept` (userspace) and `build/scx_percept.bpf.o`; `make test` runs all `tests/test_*.c`. `SCX_INCLUDE=third_party/scx/scheds/include`.

- [ ] **Step 1: Write `scripts/setup.sh`**

Installs `clang llvm libbpf-dev libelf-dev zlib1g-dev libjansson-dev pkg-config make git bpftrace stress-ng python3-matplotlib`; clones `https://github.com/sched-ext/scx` into `third_party/scx` (shallow, pinned to the commit printed by `git rev-parse HEAD` on first clone and recorded in `scripts/SCX_COMMIT`); runs `bpftool btf dump file /sys/kernel/btf/vmlinux format c > build/vmlinux.h`. Idempotent. Prints a summary and exits non-zero if any tool missing.

- [ ] **Step 2: User runs setup (needs sudo). Ask in chat, do not run `sudo` yourself.**

Run (user): `bash scripts/setup.sh`
Expected: last line `setup ok`.

- [ ] **Step 3: Write `src/scx_percept.h`**

```c
enum percept_class { CLASS_BACKGROUND = 0, CLASS_PERCEPTIBLE = 1 };
enum sched_state { STATE_NORMAL = 0, STATE_PRESSURE = 1 };
struct class_entry { __u32 cls; __u64 set_ns; };            /* value of class_map, key = tgid */
struct percept_cfg { __u64 slice_percept_ns, slice_bg_ns, slice_bg_pressure_ns;
                     __u32 weight_boost; __u64 t_hi_ns, t_lo_ns; __u32 n_hi, n_lo;
                     __u64 window_ns; __u32 budget_pct; __u64 floor_ns; __u64 stale_ns;
                     __u32 guard_slices; };
struct percept_stats { __u64 nr_enq_percept, nr_enq_bg, nr_transitions, state,
                       nr_guard_flagged, nr_budget_deferred; };
```
Defaults as `#define`s from Global Constraints (`DEF_SLICE_PERCEPT_NS 1000000ULL` etc.).

- [ ] **Step 4: Write `src/scx_percept.bpf.c` as a minimal global-FIFO scheduler**

Copy structure of `third_party/kernel-examples/scx_simple.bpf.c` (kernel v7.0 example, fetched by setup; scx repo no longer ships C examples): one shared DSQ, `select_cpu`, `enqueue`, `dispatch`, `init`, `exit`. Add `bpf_printk("scx_percept enqueue pid=%d", p->pid)` in `ops.enqueue` (temporary; removed in Task 5). `SCX_OPS_DEFINE(percept_ops, ..., .name = "percept")`.

- [ ] **Step 5: Write `src/scx_percept.c` loader**

`main(int argc, char **argv)`: parse `--verbose`, open/load/attach skeleton via `SCX_OPS_OPEN/LOAD/ATTACH` macros from scx `common.h`; loop printing `uei` exit info every second; detach on SIGINT. No signal polling yet.

- [ ] **Step 6: Write `Makefile`**

Targets: `build/vmlinux.h` (bpftool), `build/scx_percept.bpf.o` (`clang -g -O2 -target bpf -D__TARGET_ARCH_x86 -I build -I $(SCX_INCLUDE) -c`), `build/scx_percept.skel.h` (`bpftool gen skeleton`), `build/scx_percept` (`cc -I build -I src -lbpf -lelf -lz -ljansson`), `test` (compile and run each `tests/test_*.c` with `src/*.c` except `scx_percept.c`), `clean`.

- [ ] **Step 7: Build**

Run: `make`
Expected: `build/scx_percept` exists; `llvm-objdump -h build/scx_percept.bpf.o | grep -c struct_ops` ≥ 1.

- [ ] **Step 8: Commit**

```bash
git add scripts Makefile src
git commit -m "feat: build skeleton for scx_percept (global FIFO, no policy yet)"
```

---

### Task 2: First load and progress-report screenshot — GATE

**Files:** none new.

- [ ] **Step 1: Ask user for go to load the scheduler. Stop here until they say yes.**

- [ ] **Step 2: Load with a safety timeout**

Run (as root, one terminal): `timeout 30 ./build/scx_percept --verbose`
Run (second terminal): `sudo cat /sys/kernel/tracing/trace_pipe | grep -m5 scx_percept`
Expected: `cat /sys/kernel/sched_ext/root/ops` prints `percept` while loaded; trace_pipe shows `scx_percept enqueue pid=...` lines; after 30 s state returns to `disabled`.

- [ ] **Step 3: Screenshot both terminals, save `docs/progress/2026-11-XX-callback.png`**

- [ ] **Step 4: Commit**

```bash
git add docs/progress
git commit -m "docs: screenshot of scx_percept enqueue callback running"
```

---

### Task 3: Class map and inheritance in BPF

**Files:**
- Modify: `src/scx_percept.bpf.c`, `src/scx_percept.c`
- Test: `tests/test_classmap.c` (userspace-side helper tests), integration check in step 6

**Interfaces:**
- Produces (BPF): `class_map` (`BPF_MAP_TYPE_HASH`, key `__u32 tgid`, value `struct class_entry`, max 65536); `task_ctx` per-task storage with `__u32 cls; __u64 enq_ns; __u32 full_slices; __u8 cpu_bound;`; `cfg` and `stats` as `.bss` globals; `static __u32 task_class(struct task_struct *p)` = map lookup by `p->tgid`, stale (`now - set_ns > cfg.stale_ns`) → BACKGROUND; INFRA by comm match in `ops.init_task` sets `cls = PERCEPTIBLE` with a permanent flag.
- Produces (userspace): `int classmap_set(int map_fd, __u32 tgid, __u32 cls, __u64 now_ns)`; `int classmap_clear(int map_fd, __u32 tgid)`; CLI `--mark-pid PID` for manual testing.

- [ ] **Step 1: Write failing test `tests/test_classmap.c`**

`test_infra_comm_match`: `is_infra_comm("pipewire") == 1`, `is_infra_comm("pipewire-pulse") == 1`, `is_infra_comm("chrome") == 0`, `is_infra_comm("") == 0`. Function lives in `src/scx_percept.h` as `static inline` using the INFRA list so BPF and userspace share it (BPF-safe: fixed-length `char comm[16]` compare, no libc).
`test_stale_entry_is_background`: `entry_class(&(struct class_entry){.cls=1,.set_ns=0}, now=6e9, stale=5e9) == CLASS_BACKGROUND`; with `set_ns = 2e9` → PERCEPTIBLE.

- [ ] **Step 2: Run `make test`** → FAIL (symbols undefined).

- [ ] **Step 3: Implement `is_infra_comm` and `entry_class` in `src/scx_percept.h`; add map, `task_ctx`, `task_class()`, `ops.init_task` inheritance (parent lookup via `bpf_task_from_pid(p->real_parent->tgid)` or `args->fork` path) in BPF; `classmap_set/clear` and `--mark-pid` in userspace.**

- [ ] **Step 4: Run `make test`** → PASS. `make` builds.

- [ ] **Step 5 (GATE, needs go): integration check**

Load with `--mark-pid $(pgrep -o gnome-terminal)`; stats line must show `nr_enq_percept` rising and INFRA comms (`gnome-shell`) counted PERCEPTIBLE without `--mark-pid`.

- [ ] **Step 6: Commit** `feat: class map, fork inheritance, INFRA allow-list`

---

### Task 4: Userspace signals: process tree, focus, audio

**Files:**
- Create: `src/proctree.h/.c`, `src/signals.h/.c`, `tests/test_proctree.c`, `tests/test_signals.c`, `tests/fixtures/pw-dump-two-streams.json`, `tests/fixtures/pw-dump-empty.json`, `tests/fixtures/gdbus-focus.txt`
- Modify: `src/scx_percept.c` (poll loop)

**Interfaces:**
- `int proctree_descendants(pid_t root, pid_t *out, int max)` → count, includes root; reads `/proc/*/stat` ppid once per call (one pass, O(n)); missing entries skipped.
- `int proctree_comm(pid_t pid, char out[16])`.
- `int focus_parse(const char *gdbus_out, pid_t *pid)`; `pid_t focus_poll(void)` runs `gdbus call --session --dest org.gnome.Shell --object-path /org/cse506/Focus --method org.cse506.Focus.GetFocused`.
- `int audio_parse(const char *json, pid_t *out, int max)` → PIDs of nodes with `media.class` starting `Stream/Output/Audio` and `state == "running"`; `int audio_poll(pid_t *out, int max)` runs `pw-dump`.
- Poll loop in `scx_percept.c`: focus every 100 ms, audio every 500 ms; perceptible set = descendants(focus) ∪ descendants(each audio pid); diff against previous set → `classmap_set` for added, `classmap_clear` for removed; refresh `set_ns` for all current every 1 s (so staleness works).

- [ ] **Step 1: Failing tests**

`test_walk_self`: `proctree_descendants(getpid(), ...)` returns ≥ 1 and contains `getpid()`; after `fork()` child sleeping, returns 2.
`test_walk_missing_pid`: `proctree_descendants(999999, ...)` returns 0, no crash.
`test_focus_parse`: `"(12345, 'google-chrome', 'Title')"` → 12345; `"(false, '')"` → returns −1.
`test_pwdump_two_streams`: fixture with two running output streams (pids 14797, 2222) and one `suspended` → exactly `{14797, 2222}`.
`test_pwdump_parse_garbage`: `"not json"` and `""` → 0, no crash.

- [ ] **Step 2: `make test`** → FAIL.
- [ ] **Step 3: Implement.** Use jansson for `audio_parse`; `popen` with 2 s timeout for `_poll` functions.
- [ ] **Step 4: `make test`** → PASS.
- [ ] **Step 5: Wire poll loop into `scx_percept.c`; `--dry-run` flag prints the perceptible set every second without loading BPF (no GATE needed).**

Run: `DBUS_SESSION_BUS_ADDRESS=... ./build/scx_percept --dry-run` (as user; requires the focus extension loaded, see `notes/setup.md`)
Expected: prints focused PID tree; when music plays, audio PIDs appear.

- [ ] **Step 6: Commit** `feat: focus/audio signal polling and process-tree expansion`

---

### Task 5: NORMAL-state dispatch

**Files:** Modify `src/scx_percept.bpf.c`.

**Interfaces:**
- Produces: `DSQ_SHARED` (id 0) vtime-ordered; `ops.enqueue` → `scx_bpf_dsq_insert_vtime(p, DSQ_SHARED, slice, vtime, flags)` with slice by class; `ops.stopping` advances `p->scx.dsq_vtime += runtime * 100 / weight_eff` where `weight_eff = p->scx.weight * (cls==PERCEPTIBLE ? cfg.weight_boost : 1)`; `ops.enable` clamps new task vtime to `vtime_now - slice` (standard anti-starvation). Remove `bpf_printk` from Task 1.

- [ ] **Step 1: Implement.** Follow `scx_simple` vtime mode; the only additions are class-dependent slice and weight.
- [ ] **Step 2: `make`** builds; `make test` passes.
- [ ] **Step 3 (GATE): load 60 s with `stress-ng --cpu 12` and a `--mark-pid` on a `yes > /dev/null` process; `top` shows the marked process at roughly 4× the CPU share of one stress worker.**
- [ ] **Step 4: Commit** `feat: NORMAL state: shared vtime queue with perceptible boost`

---

### Task 6: Pressure detector (pure C + BPF)

**Files:**
- Create: `src/detector.h`, `src/detector.c`, `tests/test_detector.c`
- Modify: `src/scx_percept.bpf.c` (`ops.running` records wait; timer every `window_ns` calls `detector_tick`)

**Interfaces:**
- `struct detector_state { __u32 hist[8]; __u32 state; __u32 hi_count, lo_count; __u64 last_window_ns; };`
- `static inline void detector_record(struct detector_state *d, __u64 wait_ns)` — bucket boundaries (µs): 0–100, 100–250, 250–500, 500–1000, 1000–2000, 2000–4000, 4000–8000, 8000+.
- `static inline __u64 detector_p95_ns(const struct detector_state *d)` — lower bound of the bucket where cumulative count crosses 95 %; 0 if no samples.
- `static inline __u32 detector_tick(struct detector_state *d, const struct percept_cfg *c)` — applies `T_hi/N_hi/T_lo/N_lo` rules, clears histogram, returns new state.
- BPF: `ops.enqueue` stores `tctx->enq_ns = now`; `ops.running` if `cls==PERCEPTIBLE && !cpu_bound` → `detector_record(now - enq_ns)`; `bpf_timer` every `cfg.window_ns` → `detector_tick`, writes `stats.state`, increments `stats.nr_transitions` on change.

- [ ] **Step 1: Failing tests `tests/test_detector.c`**

`test_p95_empty` → 0. `test_p95_all_low`: 100 samples at 50 µs → p95 == 0 (bucket lower bound). `test_enter_after_n_hi`: feed 3 windows each with 100 samples at 3 ms → state PRESSURE after 3rd tick, not after 2nd. `test_exit_after_n_lo`: from PRESSURE, 19 windows at 100 µs → still PRESSURE; 20th → NORMAL. `test_hysteresis_no_flap`: alternate windows of 3 ms and 100 µs for 100 ticks → `nr_transitions <= 1`. `test_no_samples_decays_to_normal`: from PRESSURE, 20 empty windows → NORMAL (Review Focus 1).

- [ ] **Step 2: `make test`** → FAIL.
- [ ] **Step 3: Implement `detector.h` (all `static inline`, no libc, BPF-safe loops with constant bounds).**
- [ ] **Step 4: `make test`** → PASS.
- [ ] **Step 5: Wire into BPF; `make`.** Userspace stats line prints `state=NORMAL|PRESSURE transitions=N p95_us=...` (read `stats` global every second).
- [ ] **Step 6 (GATE): load; with `stress-ng --cpu 24` and marked `yes` process, stats should show transitions to PRESSURE; with no load, stays NORMAL.**
- [ ] **Step 7: Commit** `feat: pressure detector with asymmetric hysteresis`

---

### Task 7: PRESSURE-state dispatch: strict queue, preemption, budget, floor

**Files:** Modify `src/scx_percept.bpf.c`; create `tests/test_budget.c` + `src/budget.h`.

**Interfaces:**
- `DSQ_PERCEPT` (id 1). In PRESSURE: PERCEPTIBLE non-flagged tasks enqueue to `DSQ_PERCEPT`; `ops.dispatch` consumes `DSQ_PERCEPT` first, then `DSQ_SHARED` only if `budget_take(slice)` succeeds or the task's `last_run_ns + cfg.floor_ns <= now` (floor).
- `ops.select_cpu` in PRESSURE for PERCEPTIBLE: pick idle CPU via `scx_bpf_select_cpu_dfl`; if none idle, `scx_bpf_kick_cpu(cpu_of_a_BACKGROUND_task, SCX_KICK_PREEMPT)` for the CPU found by scanning `nr_cpu_ids` for a running BACKGROUND task (per-CPU `cpu_ctx.running_cls` maintained in `ops.running/stopping`).
- `src/budget.h`: `struct budget { __u64 tokens_ns, cap_ns, last_refill_ns; }`; `budget_refill(b, now, pct, nr_cpus, window_ns)` adds `pct/100 * nr_cpus * elapsed`, capped at `cap_ns = one window's worth`; `int budget_take(b, ns)` → 1 and subtracts if enough, else 0.
- BACKGROUND slice 20 ms in PRESSURE.

- [ ] **Step 1: Failing tests `tests/test_budget.c`**: `test_refill_rate`: 12 CPUs, 25 %, 10 ms elapsed → tokens == 30 ms. `test_cap`: refill 1 s → tokens == cap. `test_take_insufficient` → 0, tokens unchanged.
- [ ] **Step 2: `make test`** → FAIL. **Step 3: implement `budget.h`.** **Step 4: PASS.**
- [ ] **Step 5: Wire into BPF (state-dependent enqueue/dispatch/select_cpu). `make`.** Stats: `nr_budget_deferred` increments when a BACKGROUND task was skipped for lack of budget.
- [ ] **Step 6 (GATE): load; `stress-ng --cpu 24` + marked `yes`: in PRESSURE, `top` shows stress workers at ≈25 % aggregate of total CPU and marked process at ~100 % of one core; `nr_budget_deferred` > 0; stress workers never show 0 % for >100 ms (floor).**
- [ ] **Step 7: Commit** `feat: PRESSURE state: strict queue, preemption, token-bucket budget with floor`

---

### Task 8: CPU-bound guard

**Files:** Modify `src/scx_percept.bpf.c`; extend `tests/test_detector.c` with guard model in `src/guard.h`.

**Interfaces:**
- `src/guard.h`: `static inline int guard_update(__u32 *full_slices, __u8 *cpu_bound, int slice_exhausted, __u32 threshold)` → sets `cpu_bound=1` when `full_slices` reaches threshold; any `slice_exhausted==0` resets both to 0. Returns new flag.
- BPF `ops.stopping(p, runnable)`: `slice_exhausted = (p->scx.slice == 0)`; call `guard_update` for PERCEPTIBLE tasks; `stats.nr_guard_flagged++` on 0→1.
- Flagged tasks: enqueue to `DSQ_SHARED` with no weight boost even in PRESSURE; exempt from `budget_take` (always dispatched like PERCEPTIBLE from the budget's view); waits not recorded in detector.

- [ ] **Step 1: Failing tests**: `test_guard_flags_at_threshold` (7 exhausted → 0, 8th → 1); `test_guard_resets_on_sleep` (5 exhausted, 1 sleep, 7 exhausted → 0).
- [ ] **Step 2–4: FAIL, implement, PASS.**
- [ ] **Step 5: Wire into BPF. `make`.**
- [ ] **Step 6 (GATE): load; mark a `yes` process → within ~10 ms `nr_guard_flagged` becomes 1; mark a `sleep 0.001` loop → stays 0. Under `stress-ng` in PRESSURE the flagged `yes` still gets CPU (`guard_flagged_task_still_dispatched`).**
- [ ] **Step 7: Commit** `feat: CPU-bound guard for perceptible trees`

---

### Task 9: Evaluation harness

**Files:**
- Create: `eval/trace_latency.bt`, `eval/run.sh`, `eval/workloads/stress.sh`, `eval/workloads/build_loop.sh`, `eval/workloads/agent_loop.sh`, `eval/baselines.sh`, `eval/README.md`

**Interfaces:**
- `eval/trace_latency.bt`: bpftrace script taking a comma-separated PID list via `$1`; records `sched_wakeup → sched_switch` latency for those PIDs into `@lat` histogram and prints p50/p95/p99 in µs as a final CSV line `pid_set,p50,p95,p99,n`.
- `eval/run.sh SCHED WORKLOAD RUNS` where `SCHED ∈ {eevdf, nice19, bpfland, percept}`, `WORKLOAD ∈ eval/workloads/*.sh`; each run: start scheduler (via `eval/baselines.sh start SCHED`), start workload (prints its background PIDs to `$WORK_PIDS` file), start foreground probe (`eval/fg_probe.sh`: a `yes`-free latency probe — a loop that sleeps 1 ms then does 100 µs of work, marked PERCEPTIBLE under percept), run `trace_latency.bt` for 30 s on probe PID, record workload throughput (bogo-ops or loop iterations), append row to `eval/results/<date>.csv` with columns `sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns`.
- `eval/baselines.sh start|stop {eevdf|nice19|bpfland|percept}`: `bpfland` runs `third_party/scx/build/scheds/rust/scx_bpfland` (built per scx README); `nice19` applies `renice 19` to workload PIDs.
- `xruns` from `pw-top -b -n 1` delta if audio playing, else 0.

- [ ] **Step 1: Write `trace_latency.bt`; verify on an unloaded system** — Run: `sudo bpftrace eval/trace_latency.bt "$$"` for 5 s. Expected: a CSV line with `n > 0`.
- [ ] **Step 2: Write workloads and `fg_probe.sh`; verify each prints PIDs and runs for `$DURATION` seconds.**
- [ ] **Step 3: Write `run.sh` and `baselines.sh`; `eevdf` path needs no scheduler load — run `eval/run.sh eevdf eval/workloads/stress.sh 1` end to end.** Expected: one CSV row.
- [ ] **Step 4 (GATE): `eval/run.sh percept eval/workloads/stress.sh 1`** → one row with `transitions > 0`.
- [ ] **Step 5: Commit** `feat: evaluation harness (bpftrace latency, workloads, baselines)`

---

### Task 10: Sweeps and plots

**Files:** Create `eval/sweep.sh`, `eval/plot.py`, `tests/test_plot.py` (optional, pytest on CSV → aggregated table).

**Interfaces:**
- `eval/sweep.sh PARAM VALUES...` runs `run.sh percept <workload> 5` with `SCX_PERCEPT_ARGS="--$PARAM=$v"`; userspace must accept `--t-hi-us`, `--budget-pct`, `--n-lo`, `--guard-slices`, `--weight-boost` (add to `scx_percept.c` arg parsing, writing `cfg` before load).
- `eval/plot.py results.csv outdir/` → `latency_by_sched.png` (box plot of p95 per scheduler per workload), `tradeoff_<param>.png` (p95 vs bg_throughput, one point per value, error bars), `state_timeline.png` if a transitions log exists.

- [ ] **Step 1: Add cfg CLI flags; `./build/scx_percept --help` lists them.**
- [ ] **Step 2: `plot.py` with a 3-row synthetic CSV produces both PNGs.**
- [ ] **Step 3 (GATE): run one sweep (`t-hi-us 500 1000 2000 4000`) on `stress.sh`.**
- [ ] **Step 4: Commit** `feat: parameter sweeps and plots`

---

## Self-review notes

- Spec coverage: classification (T3, T4), INFRA (T3), NORMAL (T5), detector + hysteresis (T6), PRESSURE budget/floor/preemption (T7), guard (T8), staleness (T3, T6), eval scenarios/metrics/baselines/sweeps/ablation (T9, T10; ablation = `--no-infra-list` flag, add to T10 Step 1). Chrome stretch intentionally excluded. Progress-report screenshot (T2).
- Names used consistently: `class_map`, `task_ctx`, `cfg`, `stats`, `DSQ_SHARED`, `DSQ_PERCEPT`, `detector_*`, `budget_*`, `guard_update`, `classmap_set/clear`, `proctree_descendants`, `focus_poll`, `audio_poll`.
- Review Focus items each pinned to a named test above.

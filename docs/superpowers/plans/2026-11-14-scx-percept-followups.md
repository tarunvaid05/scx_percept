# scx_percept Follow-ups Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Finish every non-gated item from the Nov 13 progress report's "Remaining Work" list so the only work left needs root on the user's desktop.

**Architecture:** Same layout as the main plan: header-only pure-C policy units (`src/*.h`) shared by BPF and unit tests, a libbpf loader (`src/scx_percept.c`), a bash/bpftrace/python harness under `eval/`. New work adds a guard-state struct with fork inheritance and a two-threshold clear rule, a fixed-size transition log in BPF bss drained by the loader, a fairness workload plus Jain's index in the CSV, a Chrome frame-time probe over the DevTools protocol, the deferred review minors that are cheap, the scx_bpfland baseline binary, and the final-report skeleton.

**Tech Stack:** C (clang BPF, cc), bash, Python 3.12 (stdlib + matplotlib), bpftrace, Rust stable (scx_bpfland only), LaTeX (usenix template).

**Spec:** `docs/superpowers/specs/2026-10-28-perceptibility-scheduler-design.md`; "Remaining Work" in `progress/progress.tex`; deferred minors in `.superpowers/sdd/2026-11-04-scx-percept/final-review.md`.

## Global Constraints

- HARD RULE: never load a sched_ext scheduler or run `sudo` in this session. Steps marked GATE are run by the user; record their evidence afterwards.
- Policy logic lives in header-only units testable with `make test` (plain `cc`), BPF files only glue.
- CSV schema: `sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,jain,tag` after Task 3 (`jain` empty when a workload has no per-tree metric).
- Defaults from the spec stay: guard threshold 8 exhausted slices; new clear threshold 4 short slices (tunable `--guard-clear-slices`).
- Every commit: `make` and `make test` pass.

## Review Focus

1. Flagged perceptible task forks a child (make -> cc1): child must start flagged, not boosted. Test: `test_guard_inherit_copies_flag` (Task 1).
2. Flagged task preempted once (short slice from a kick) must not lose the flag; 4 consecutive short slices must. Test: `test_guard_clear_needs_n_short` (Task 1).
3. Transition log overflow (more than 256 transitions between drains) must report loss, never read garbage. Test: `test_translog_overflow` (Task 2).
4. Jain's index with one tree, all-zero trees or empty input must not divide by zero. Test: `tests/test_jain.py` (Task 3).
5. `--t-lo-us` >= `--t-hi-us` or a non-numeric value must be rejected before load. Test: `test_cfg_validate` (Task 5).

---

### Task 1: Guard hardening — fork inheritance and N-short-slice clear

**Files:**
- Modify: `src/guard.h`, `tests/test_guard.c`, `src/scx_percept.h` (cfg field + default + CFG_DEFAULTS), `src/scx_percept.bpf.c` (task_ctx, stopping, init_task), `src/scx_percept.c` (`--guard-clear-slices`, help, verbose cfg line)

**Interfaces:**
- Produces: `struct guard_state { __u32 full_slices; __u32 short_slices; __u8 cpu_bound; }` in `guard.h`.
- `static inline int guard_update(struct guard_state *g, int slice_exhausted, __u32 threshold, __u32 clear_threshold)` returns new `cpu_bound`. Exhausted slice: `short_slices = 0`, `full_slices++` (saturating), flag when `full_slices >= threshold`. Short slice: `full_slices = 0`; if flagged, `short_slices++` and clear flag (and `short_slices = 0`) only when `short_slices >= clear_threshold`; if not flagged, nothing else.
- `static inline void guard_inherit(struct guard_state *child, const struct guard_state *parent)`: child = `{ .cpu_bound = parent->cpu_bound, .full_slices = parent->cpu_bound ? threshold-agnostic copy of parent->full_slices : 0, .short_slices = 0 }` — copy `full_slices` and `cpu_bound`, zero `short_slices`.
- `cfg.guard_clear_slices` (`__u32`, `DEF_GUARD_CLEAR_SLICES 4U`). CLI `--guard-clear-slices N`, rejected when 0.
- BPF `task_ctx` replaces `full_slices`/`cpu_bound` with `struct guard_state guard;` — every `tctx->cpu_bound` reader becomes `tctx->guard.cpu_bound` (`strict_eligible`, `running`, `stopping`).

- [x] **Step 1: Rewrite `tests/test_guard.c` for the new interface**

Keep the five existing tests ported to `struct guard_state` (clear-on-sleep tests now use `clear_threshold = 1` to keep their meaning), add:

```c
static void test_guard_clear_needs_n_short(void)
{
	struct guard_state g = { 0 };
	for (int i = 0; i < 8; i++) guard_update(&g, 1, 8, 4);
	CHECK(g.cpu_bound == 1);
	for (int i = 0; i < 3; i++) CHECK(guard_update(&g, 0, 8, 4) == 1);  /* preempt kicks: still flagged */
	CHECK(guard_update(&g, 1, 8, 4) == 1 && g.short_slices == 0);    /* one full slice resets the short streak */
	for (int i = 0; i < 3; i++) CHECK(guard_update(&g, 0, 8, 4) == 1);
	CHECK(guard_update(&g, 0, 8, 4) == 0);                            /* 4th consecutive short slice clears */
	CHECK(g.cpu_bound == 0 && g.full_slices == 0 && g.short_slices == 0);
}
static void test_guard_short_streak_only_counts_when_flagged(void)
{
	struct guard_state g = { 0 };
	for (int i = 0; i < 5; i++) guard_update(&g, 0, 8, 4);
	CHECK(g.short_slices == 0 && g.cpu_bound == 0);
}
static void test_guard_inherit_copies_flag(void)
{
	struct guard_state parent = { .full_slices = 9, .short_slices = 2, .cpu_bound = 1 }, child;
	guard_inherit(&child, &parent);
	CHECK(child.cpu_bound == 1 && child.full_slices == 9 && child.short_slices == 0);
	struct guard_state calm = { .full_slices = 3 }, c2;
	guard_inherit(&c2, &calm);
	CHECK(c2.cpu_bound == 0 && c2.full_slices == 3);
}
```

- [x] **Step 2: `make test`** → FAIL (compile error: `struct guard_state` undefined).
- [x] **Step 3: Implement `guard.h` per Interfaces; add `guard_clear_slices` to `percept_cfg`, default and `PERCEPT_CFG_DEFAULTS`.**
- [x] **Step 4: BPF: `task_ctx.guard`; `stopping` calls `guard_update(&tctx->guard, guard_slice_exhausted(ran, tctx->slice_ns), cfg.guard_slices, cfg.guard_clear_slices)`; in `percept_init_task` on `args->fork`, fetch the parent task with `bpf_task_from_pid(p->pid == tgid ? ptgid : tgid)` (process: real parent; thread: group leader), `bpf_task_storage_get(&task_ctx_stor, parent, 0, 0)`, `guard_inherit(&tctx->guard, &ptctx->guard)` when non-NULL, `bpf_task_release(parent)`. Keep the existing class_map inheritance.**
- [x] **Step 5: Loader: `OPT_GUARD_CLEAR`, long option `guard-clear-slices`, help line `      --guard-clear-slices N  short slices before the CPU-bound flag clears (4)`, validation `!c->guard_clear_slices` joins the invalid-value check, verbose cfg line prints `guard_clear=%u`.**
- [x] **Step 6: `make && make test`** → all OK; `./build/scx_percept --help | grep guard-clear` prints the line.
- [x] **Step 7: Commit** `feat: guard flag inherited at fork, cleared only after N short slices`

---

### Task 2: Transition log and state timeline plot

**Files:**
- Create: `src/translog.h`, `tests/test_translog.c`
- Modify: `src/scx_percept.bpf.c` (window_timerfn), `src/scx_percept.c` (drain + print), `eval/run.sh` (keep log), `eval/plot.py` (`state_timeline.png`), `tests/test_plot.py`, `eval/README.md`

**Interfaces:**
- `translog.h`: `#define TRANSLOG_SIZE 256`; `struct translog_entry { __u64 ts_ns; __u32 state; __u32 pad; }`; `struct translog { struct translog_entry e[TRANSLOG_SIZE]; __u64 head; }` (head = total entries ever written).
- `static inline void translog_push(struct translog *l, __u64 ts_ns, __u32 state)` writes `e[head % SIZE]` then `head++`.
- `static inline int translog_drain(const struct translog *l, __u64 *seen, struct translog_entry *out, int max, __u64 *lost)`: copies entries `[*seen, head)` oldest first into `out` (at most `max`), advances `*seen`; if `head - *seen > TRANSLOG_SIZE`, sets `*lost = head - *seen - TRANSLOG_SIZE`, skips those and copies the newest SIZE. Returns count copied.
- BPF: global `struct translog translog;` in bss; `window_timerfn` pushes `(bpf_ktime_get_ns(), new)` on `new != old`.
- Loader: every tick (100 ms) drains and prints `transition t_ms=<(ts - start_ns)/1e6 as %.1f> state=<NORMAL|PRESSURE>`; `start_ns` = `monotonic_now_ns()` captured right before `SCX_OPS_ATTACH` (same clock as `bpf_ktime_get_ns`). On loss prints `transition lost=<n>`.
- `run.sh`: after each run copies `$TMP/sched.log` to `eval/results/logs/<date>/<sched>_<wname>_<run>[_<tag with / and = replaced by ->].log` (only when the file is non-empty).
- `plot.py results.csv outdir/ [logdir/]`: with a third argument, `state_timeline.png` — one row per log file, step plot of state (0 NORMAL, 1 PRESSURE) vs t_ms, file stem as row label; at most 12 rows (newest first).

- [x] **Step 1: Write `tests/test_translog.c`**: `test_translog_push_drain` (push 3, drain gets 3 in order, second drain gets 0), `test_translog_overflow` (push 300, drain with max 512 returns 256, `lost == 44`, first returned ts is entry 44's), `test_translog_drain_max` (push 10, drain max 4 twice then 2 → 4,4,2 with `seen` advancing).
- [x] **Step 2: Add `python3 tests/test_plot.py` case `test_timeline_from_logs`**: writes `logdir/percept_stress_1.log` with lines `state=NORMAL ...` (ignored), `transition t_ms=1200.0 state=PRESSURE`, `transition t_ms=3400.5 state=NORMAL`; runs plot.py with the third arg; asserts `state_timeline.png` > 1000 bytes. Update `HEADER` to include `jain` (Task 3 schema) now, so the header is edited once.
- [x] **Step 3: `make test`** → FAIL (translog.h missing; timeline test fails).
- [x] **Step 4: Implement `translog.h`, BPF push, loader drain/print, `run.sh` log copy, `plot.py` timeline.**
- [x] **Step 5: `make && make test`** → OK. `eval/plot.py` with no third arg still produces the two existing figures (test keeps passing).
- [x] **Step 6: README: document `transition` lines, `eval/results/logs/`, third plot argument.**
- [x] **Step 7: Commit** `feat: transition log in BPF, per-run scheduler logs, state timeline plot`

---

### Task 3: Fairness workload and Jain's index

**Files:**
- Create: `eval/workloads/fair.sh`, `eval/jain.py`, `tests/test_jain.py`
- Modify: `eval/run.sh` (header, `jain` column), `eval/plot.py` (`load` tolerates missing column), `eval/README.md`, `docs/progress/2026-11-13-results.csv` untouched

**Interfaces:**
- `jain.py`: `def jain(xs: list[float]) -> float` = `(sum x)^2 / (n * sum x^2)`; returns `1.0` for n == 1, `0.0` for empty or all-zero. CLI: reads one number per line on stdin, prints `%.4f`.
- `fair.sh`: `TREES` (default 4) independent `stress-ng --cpu $(( 2*nproc/TREES ))` instances, each under its own `bash -c` so each is a separate process tree; `$WORK_PIDS` lists every tree root; `$WORK_METRIC` = total bogo-ops/s; `$WORK_METRIC.trees` = one bogo-ops/s line per tree.
- `run.sh`: `jain=$( [ -s "$WORK_METRIC.trees" ] && python3 eval/jain.py < "$WORK_METRIC.trees" || echo "")`; header and row gain `jain` before `tag`; `WORK_METRIC.trees` truncated at run start.

- [x] **Step 1: `tests/test_jain.py`**: `[1,1,1,1] -> 1.0`; `[4,0,0,0] -> 0.25`; `[3,1] -> 0.8`; `[] -> 0.0`; `[0,0] -> 0.0`; `[7] -> 1.0`; CLI round trip prints `0.8000` for `3\n1\n`.
- [x] **Step 2: `make test`** → FAIL (module missing).
- [x] **Step 3: Implement `jain.py`, `fair.sh`, `run.sh` changes, `plot.py` tolerance (`r.get("jain")`).**
- [x] **Step 4: Non-root check**: `DURATION=3 WORK_PIDS=/tmp/p WORK_METRIC=/tmp/m bash eval/workloads/fair.sh` (scratchpad paths) writes 4 lines to `/tmp/m.trees` and a total to `/tmp/m`; `make test` OK.
- [x] **Step 5: README: `fair.sh`, `jain` column.**
- [x] **Step 6: Commit** `feat: fairness workload with per-tree throughput and Jain's index`

---

### Task 4: Chrome frame-time probe

**Files:**
- Create: `eval/chrome/anim.html`, `eval/chrome/frames.py`, `eval/run_chrome.sh`, `tests/test_frames.py`
- Modify: `eval/README.md`

**Interfaces:**
- `anim.html`: canvas animation; each `requestAnimationFrame` draws ~200 moving rectangles and records `performance.now()` deltas into `window.__frames` (array of ms); `window.__start()` clears and begins, `window.__stop()` returns the array.
- `frames.py --port 9222 --duration S --out frames.csv [--label L]`: stdlib-only DevTools client (HTTP `GET /json` for the page target's `webSocketDebuggerUrl`, minimal RFC 6455 text-frame client with masking), `Runtime.evaluate` `__start()`, sleep S, `Runtime.evaluate` `JSON.stringify(__stop())` with `returnByValue`, then appends `label,p50,p95,p99,n,long_frames` (ms, `long_frames` = count > 33.3 ms) to `--out`. Pure functions `percentiles(xs)` and `summarize(xs) -> dict` importable without a running Chrome. `--chrome-pid` not needed: the caller marks Chrome.
- `run_chrome.sh SCHED RUNS` (root): launches `google-chrome --user-data-dir=<tmp> --remote-debugging-port=9222 --new-window file://.../anim.html` as the desktop user (`sudo -u #SUDO_UID` with the user's `DISPLAY`/`WAYLAND_DISPLAY`/`XDG_RUNTIME_DIR`), waits for `/json`, then per run: `baselines.sh start $SCHED` with `PROBE_PID` = Chrome's browser pid (percept marks the whole tree), starts `eval/workloads/stress.sh`, runs `frames.py --duration $DURATION`, stops workload and scheduler. CSV `eval/results/<date>-frames.csv` header `sched,run,p50,p95,p99,n,long_frames`.

- [x] **Step 1: `tests/test_frames.py`**: imports `eval/chrome/frames.py` as module (`importlib` by path): `summarize([16.7]*99 + [50.0])` → `p50 == 16.7`, `long_frames == 1`, `n == 100`; `summarize([])` → zeros; websocket frame encode/decode round trip for a 200-byte text payload (`ws_encode_text` / `ws_decode`), and a 70000-byte payload (8-byte length form).
- [x] **Step 2: `make test`** → FAIL.
- [x] **Step 3: Implement `frames.py`, `anim.html`, `run_chrome.sh`.**
- [x] **Step 4: Headless smoke test (no root)**: `google-chrome --headless=new --remote-debugging-port=9333 --user-data-dir=<scratch> file://$PWD/eval/chrome/anim.html &` then `python3 eval/chrome/frames.py --port 9333 --duration 3 --out <scratch>/f.csv --label smoke`; the CSV row has `n >= 60`. Kill Chrome.
- [x] **Step 5: README section "Chrome frame time".**
- [x] **Step 6: Commit** `feat: Chrome frame-time probe over DevTools protocol`

---

### Task 5: Cheap review minors (M4, M9, M10, M11, M12, M14, M15)

**Files:**
- Modify: `src/detector.h` (M4), `src/scx_percept.bpf.c` (M9), `Makefile` (M10), `src/scx_percept.c` (M11), `src/signals.c` (M12), `eval/baselines.sh` (M14), `eval/README.md` (M15)
- Create: `src/cfgcheck.h`, `tests/test_cfgcheck.c`

**Interfaces:**
- `cfgcheck.h`: `static inline int parse_u64(const char *s, __u64 *out)` (0 on full-string decimal parse, -1 otherwise); `static inline const char *cfg_validate(const struct percept_cfg *c)` returns NULL when valid, else a static message: `"t-lo-us must be below t-hi-us"`, `"budget-pct must be <= 100"`, `"n-hi, n-lo, window-us, weight-boost, guard-slices, guard-clear-slices and slices must be non-zero"`.
- Loader: each numeric option goes through `parse_u64`; failure prints `invalid value for --<opt>: <arg>` and exits 1; `cfg_validate` replaces the inline check.
- M4: `detector_record` uses `__sync_fetch_and_add(&d->hist[b], 1)` (works in both cc and BPF).
- M9: `select_cpu` idle path and ENQ_LAST path bump `nr_enq_percept`/`nr_enq_bg` via a shared `count_enqueue(cls)` helper.
- M10: Makefile python loop `if ! python3 $$t >$$log 2>&1; then status=1; fi; tail -1 $$log`.
- M12: `FOCUS_CMD`/`AUDIO_CMD` use `/usr/bin/timeout`, `/usr/bin/gdbus`, `/usr/bin/pw-dump`.
- M14: `PIDFILE="${SCX_EVAL_PIDFILE:-/run/scx-eval-sched.pid}"` when root else `$XDG_RUNTIME_DIR`; `kill -KILL` only if still alive after the wait.
- M15: README note that `p95_us` in the stats line is a bucket lower bound (quantised to 0/100/250/500/1000/2000/4000/8000 us).

- [x] **Step 1: `tests/test_cfgcheck.c`**: `test_parse_u64` ("1000" ok, "abc" fail, "12x" fail, "" fail); `test_cfg_validate` (defaults → NULL; `t_lo_ns = t_hi_ns` → t-lo message; `budget_pct = 101` → budget message; `guard_clear_slices = 0` → non-zero message).
- [x] **Step 2: `make test`** → FAIL.
- [x] **Step 3: Implement all seven changes.**
- [x] **Step 4: `make && make test`** → OK; `./build/scx_percept --t-hi-us abc --dry-run` prints `invalid value for --t-hi-us: abc`, exit 1; `--t-lo-us 2000 --t-hi-us 2000 --dry-run` prints the t-lo message.
- [x] **Step 5: Commit** `fix: validate tuning args, atomic histogram, counters on idle path, review minors M10/M12/M14/M15`

---

### Task 6: scx_bpfland baseline binary

**Files:** none in repo except `eval/README.md` if the build recipe changes.

- [x] **Step 1: Install Rust (no sudo)**: `curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal` then `source ~/.cargo/env`; `rustc --version` >= 1.91.
- [x] **Step 2: `cd third_party/scx && cargo build --release -p scx_bpfland`** (background, 10-20 min). Expected: `third_party/scx/target/release/scx_bpfland` exists and `--help` runs.
- [x] **Step 3: If the build needs system packages that are missing, record the exact `apt install` line in README under a GATE note and stop this task.**
- [x] **Step 4: Commit** README changes if any: `docs: scx_bpfland build notes` — nothing to commit: README notes landed in the Task 6 ruling commit.

---

### Task 7: Final report skeleton

**Files:**
- Create: `report/report.tex` (copy of `progress/usenix2019_v3.sty` beside it), `report/Makefile` (`latexmk -pdf report.tex`)

- [x] **Step 1: Write `report/report.tex`** from the proposal template: abstract, Introduction, Design (recap from progress report, plus guard hardening and transition log), Implementation (file map, BPF/userspace split, verifier notes), Evaluation (subsections: setup; latency vs baselines `\input{tables/latency.tex}`; sweeps `t_hi`, `n_lo`/`t_lo`, budget; fairness; frame time; audio; ablation; state timeline figure), Limitations (Chrome tab mapping, p95 quantisation, flapping if unresolved), Related Work (bpfland, LAVD, layered), Conclusion. Every number still to be measured appears as `\todo{...}` (define `\newcommand{\todo}[1]{\textcolor{red}{[#1]}}`).
- [x] **Step 2: `cd report && latexmk -pdf report.tex`** compiles without errors.
- [x] **Step 3: Commit** `docs: final report skeleton`

---

### Task 8 (GATE, user): runs that need root

- [x] `sudo scripts/load_once.sh 30` and read `trace_pipe` `scx_percept guard` lines (identify idle-desktop flagged tasks; also proves the Task 1/2 BPF changes load).
- [x] `sudo env RUNS=5 eval/sweep.sh n-lo 20 50 100`; `sudo env RUNS=5 eval/sweep.sh t-lo-us 250 500 1000`; `sudo env RUNS=5 eval/sweep.sh budget-pct 10 25 50`.
- [x] Baselines: `sudo eval/run.sh nice19 eval/workloads/stress.sh 5`, `sudo eval/run.sh bpfland eval/workloads/stress.sh 5`. (2026-12-10: nice19 done; bpfland not built, dropped from report.)
- [x] Realistic workloads x5 per scheduler: `build_loop.sh`, `agent_loop.sh`, `fair.sh`, with music playing from an unfocused player.
- [x] `sudo env SCX_PERCEPT_ARGS=--no-infra-list eval/run.sh percept eval/workloads/stress.sh 5` with `TAG=ablation`.
- [x] `sudo eval/run_chrome.sh eevdf 3; sudo eval/run_chrome.sh percept 3`.
- [x] Guard check: moved to Task 10 Step 2.
- [x] Rerun percept with `--n-lo 50`: moved to Task 10 Step 3 (night matrix).

---

### Task 9: Final-review fix pass (ONE pass; findings in `.superpowers/sdd/2026-11-14-scx-percept-followups/final-review.md`)

**Files:** `src/scx_percept.bpf.c` (init_task, stopping), `src/guard.h`, `tests/test_guard.c`, `src/cfgcheck.h`, `tests/test_cfgcheck.c`, `eval/run_chrome.sh`, `eval/README.md`, `report/report.tex`, `eval/sweep.sh` (example unchanged, now works)

- [x] **Step 1 (C1): init_task fork branch uses `bpf_get_current_task_btf()` as the parent (real_parent is still the grandparent at this point); `ptgid = cur->tgid`; drop `bpf_task_from_pid`/`bpf_task_release`. Add an ungated `bpf_printk("scx_percept fork cur=%d real_parent=%d", cur->tgid, BPF_CORE_READ(p, real_parent, tgid))` behind `trace_enqueue` so the gate can confirm the ordering on the user's kernel.**
- [x] **Step 2 (I1): RED — `tests/test_guard.c`: `guard_update(&g, exhausted, voluntary, threshold, clear_threshold)`: flagged task with pattern (exhausted, exhausted, voluntary-short) x4 clears after the 4th voluntary sleep; preempted short slices (voluntary=0) neither count nor reset; exhausted slices do not reset the voluntary count. Then GREEN in `src/guard.h`; `ops.stopping` passes `!runnable` as voluntary. Report text 159-160 (I3) softened: inheritance helps busy parents/thread pools, cc1 flag speed measured in the gate.**
- [x] **Step 3 (I2): `cfg_validate` rejects only `t_lo_ns > t_hi_ns`; message `t-lo-us must not exceed t-hi-us`; test: equal is valid, greater is rejected; `./build/scx_percept --t-hi-us 500 --dry-run` accepted.**
- [x] **Step 4 (I4): `run_chrome.sh` writes `frames.py` output to `$TMP/row.csv`, appends to `$OUT` only when `baselines.sh stop` succeeded, else prints `rejected`.**
- [x] **Step 5 (I5): README M15 note and `report/report.tex` Limitations: a `T_hi` between bounds behaves like the UPPER bound (3000 behaves as 4000) because entry is `p95 >= T_hi` on bucket lower bounds.**
- [x] **Step 6: `make && make test` → OK; commit `fix: final-review pass (fork parent via current, voluntary-sleep guard clear, t_lo<=t_hi, chrome row validity, quantisation direction)`; ledger `Final: fixed ...` lines; delete workspace per executing-plans.**
- [x] **Step 7 (GATE, user): gates ran 2026-12-10 and the report was filled (5f04b44); the one remaining todo moved to Task 10 Step 6.**

### Task 10: Overnight evaluation and literature check (added 2026-12-10; report due 2026-12-11)

Supersedes the two open Task 8 boxes and Task 9 Step 7: the `night` matrix reruns everything, including n-lo 50 on build and agent.

**Files:** `scripts/run_gates.sh` (stages `chrome2`, `night`, `nlo50`, `opt`, `opt2`), `eval/night_matrix.txt` (79 configurations), `eval/run.sh` (`SCX_EVAL_DATE`, `PROBE_ARGS`, `RUN_BASE`, `PROBE_CGROUP`, six extra CSV columns), `eval/fg_probe.c` (self-measured lateness and stretch), `eval/baselines.sh` (`idle` = SCHED_IDLE), `eval/workloads/stress_1x.sh`, `stress_05x.sh`.

- [x] **Step 1: harness built; checked by `bash -n`, `--dry-run` of every argument set, a stubbed simulation of the night loop, and `make test`. Not yet run as root.**
- [x] **Step 2 (GATE, user, at the keyboard, screen on): `sudo scripts/run_gates.sh chrome2 guard` (~20 min). Paste the guard stats lines into the gates log.** Guard stage done 2026-12-11 20:22, see the note at the end of this task.
- [x] **Step 3 (GATE, user, unattended, machine otherwise idle, no Claude session working): `sudo ROUNDS=8 MAX_HOURS=8 scripts/run_gates.sh night`. Output: `eval/results/<date>-night.csv`, `<date>-night-env.csv`, `<date>-frames.csv`, `docs/progress/<date>-gates.log`.**
- [x] **Step 4: check the night data before using it: failed-run count in the log, rows per configuration, temperature and frequency drift across rounds in the env file, bpftrace `p95` against the probe's own `late_p95`. Report medians with min and max per configuration, not means of percentiles alone. For the frame probe report the pooled share of periods later than 2 ms and 16.7 ms (a per-run p99 there rests on about 18 samples). Choose the tuned configuration from the first half of the rounds and report it on the second half. A rise in `pkg_throttle_count` between two env lines marks a throttled run.**
- [x] **Step 5: literature report written: `reports/Scheduler evaluation methodology review.md` (notes beside it in `research_notes/`). Read its "missing experiments" and "claims" sections before Step 6.**
- [x] **Step 6: rewrite the evaluation in `report/report.tex` from the night data: the separate-cgroup EEVDF baseline (`cg` tags) and SCHED_IDLE next to nice 19, the load sweep, the frame-like probe as the perception-facing result, the tuned defaults, the guard paragraph at the `\todo` (line 452). State every loss. `grep -c '\\todo{' report/report.tex` must reach 0. Make n-lo 50 and the chosen budget the shipped defaults only if the night data supports it.**
- [x] **Step 7: `make -C report`, read-through, commit.**

**Night run finished 2026-12-11 09:13** (10 rounds, 783 rows, 7 failed, 32 to 53 C, no thermal throttling): `eval/results/2026-12-11-night.csv`, `-night-env.csv`, log `docs/progress/2026-12-11-gates.log`. First look only (medians of 10 runs, us; Step 4 is still owed in full):
- stress: EEVDF with the probe in its own cgroup (`cg`) gets p95 3, p99 31 at 100% background throughput. percept n-lo 50 budget 90 gets p99 31 at 95% (14144 against 14952 bogo-ops/s); budget 50 gets 67%. nice 19 p99 1182, SCHED_IDLE p99 838. So on steady CPU hogs stock cgroup isolation matches percept for free.
- agent_loop: percept wins clearly. p99 34 against 2041 (`cg`), 1482 (nice 19), 220 (SCHED_IDLE), 3290 (EEVDF). Throughput cost depends on budget: 464 bursts at defaults, 1400 at budget 50, 1898 at budget 90, against 2430 under EEVDF.
- build_loop: tuned percept costs 3% throughput (84 against 87); its bpftrace p95 is 30 against 4, but the probe's own lateness is the same (94 against 91), so the difference is not visible to the task.
- Frame probe (4 ms every 16.7 ms): percept wake latency is good but `stretch_p99` is 7.7 to 8.1 ms against 2.2 to 2.6 ms for nice 19, SCHED_IDLE and `cg`. The perceptible task is being preempted or throttled during its burst (suspect: 1 ms perceptible slice or the CPU-bound guard). This is a loss and must be reported or fixed and re-measured (`--slice-percept-us`, `--guard-slices` with the frame probe were not in the matrix).
- Defaults (n-lo 20) flapped less than on Dec 10 (25 transitions, p99 40 us, against 92 and 1.9 ms). Not explained.
- All 7 failures are `percept stress nlo50-b10` with `fg_n=0` (bpftrace saw no probe wakeups); rounds 3, 9, 10 succeeded. Not investigated.
- Still to run at the keyboard: `sudo scripts/run_gates.sh chrome2 guard`.

**Steps 4, 6, 7 done 2026-12-11** (`eval/night_summary.py` prints the checks; report rewritten, 0 `\todo`). Outcome: 78 configurations have 10 runs, `nlo50-b10` has 3 and is left out; no temperature drift, no throttling; halves agree within 2%. Shipped defaults changed to n-lo 50, budget 75 (`src/scx_percept.h`). Not possible from the night data: the pooled share of frame periods later than 2 ms and 16.7 ms, because `fg_probe` prints percentiles only. Still open, both need root at the keyboard:
- Step 2: `sudo scripts/run_gates.sh chrome2 guard`. The report now says the guard was not evaluated on a focused build; replace that paragraph in `report/report.tex` (section "CPU-bound guard") if this is run.
- Frame stretch follow-up (new): `sudo NIGHT_MATRIX=eval/frame_matrix.txt NIGHT_LABEL=$(date +%F)-frame ROUNDS=3 MAX_HOURS=1 scripts/run_gates.sh night` (22 configurations, about 40 min), then `python3 eval/night_summary.py eval/results/<label>.csv eval/results/<label>-env.csv`. Tests whether a 2, 4 or 8 ms perceptible slice removes the 7.7 ms stretch, and runs budget 90 on build and fair.

**Frame follow-up run 2026-12-11 13:30** (66 ok, 0 failed, `eval/results/2026-12-11-frame.csv`): hypothesis confirmed. p99 stretch on stress at budget 50 is 7.7 / 7.0 / 0.8 / 0.0 ms for perceptible slices of 1 / 2 / 4 / 8 ms; agent 6.8 / 6.1 / 0.0 / 0.0. 8 ms slice costs nothing on the 1 kHz probe and raises throughput. Report updated. Open decision: make `--slice-percept-us 8000` the default. Not done because `guard_slices` and the floor grant are defined in slices (8 x 8 ms = 64 ms of CPU before a flag; floor grant becomes 8 ms per 50 ms); needs the guard gate and a rerun first. Step 2 (`chrome2 guard`) still open.

**chrome2 run 2026-12-11 17:29** (6 rounds, about 10700 frames per scheduler): long frames 0.66% EEVDF, 0.56% nice 19, 1.05% SCHED_IDLE, 0.31% percept (new defaults), 0.37% percept budget 50; p99 22.0 / 21.0 / 33.7 / 18.5 / 18.7 ms. Report Chrome section rewritten. Only the manual `guard` stage of Step 2 remains.

**Guard stage run 2026-12-11 20:22** (shipped defaults, `build_loop.sh` 60 s per phase, each in its own ghostty window; raw scheduler output in `docs/progress/2026-12-11-guard.txt`, summary in `docs/progress/2026-12-11-guard-summary.txt`; the gates log is owned by root and was not appended to).
- Earlier attempts the same evening (20:03, 20:11, 20:15) are invalid. Under `sudo` the focus query (`gdbus call --session`) could not reach the session bus, also with `--preserve-env=DBUS_SESSION_BUS_ADDRESS`; `--dry-run --verbose` as root printed `focus=-1`. Fixed in `src/signals.c` (`signals_cmd`: under sudo the focus and audio commands drop to `SUDO_UID` with `setpriv` and point at `/run/user/<uid>`; test in `tests/test_signals.c`). Evaluation runs use `--no-focus --mark-pid` and are not affected.
- Check that focus works before trusting a manual run: 24 busy loops in the focused window show 312 to 461 involuntary context switches per second each (1 ms slice); as background they show 31 to 37.
- Focused build: 11 iterations, `guard_flagged` 159 to 387. Unfocused build with Chrome focused: 132 iterations, `guard_flagged` 412 to 987. One transition in the whole run: PRESSURE from 3 s on.
- Trace (836 events since it was cleared at about 20:10, fewer than the counter): focused phase names `cc1` 7, `as` 2, `scx_percept` 14, `pw-dump` 2; unfocused phase names `chrome` 332, `ThreadPoolForeg` 90, `ServiceWorker` 43 and no compiler; busy-loop phases name 6 of 54 loops.
- Open: why the focused build is twelve times slower; why so few busy loops appear in the trace; the scheduler's own `gdbus`, `pw-dump` and `setpriv` children are flagged when its terminal is focused.
- A build started from a tmux pane is never in the focused tree (the tmux server is a child of systemd, not of the terminal).

Known threats the report must name: probe and workload share one cgroup unless tagged `cg` (this desktop has the cpu controller on per app scope, so stock EEVDF isolates a foreground app in another window); wake-to-run latency in microseconds is below perception (frame budget 16.7 ms), so the frame probe and Chrome frames carry the user-facing claim; audio showed 0 xruns under every scheduler; governor is `powersave`.

---

## Self-review notes

- Report "Remaining Work" items 1-6 map to Tasks 1-5 plus 8; item 7 (Chrome tab mapping) intentionally dropped as a limitation; item 8 (report) is Task 7 skeleton now, numbers after Task 8.
- `guard_state` is the only cross-task interface change; Task 5's `cfg_validate` lists `guard_clear_slices` from Task 1.
- CSV header edited once (Task 2 step 2 uses the Task 3 schema); run.sh writes the new header from Task 3 on.

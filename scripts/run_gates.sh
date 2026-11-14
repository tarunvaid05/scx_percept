#!/usr/bin/env bash
# scripts/run_gates.sh [STAGE...]   -- run as: sudo scripts/run_gates.sh
# Every remaining measurement that needs root, in order. Each stage appends to
# docs/progress/<date>-gates.log and the usual eval/results files; a failing
# stage stops the script so it can be re-run from that stage by name.
#
# Stages (default: all, in this order):
#   load      30 s load with --trace; collects 'scx_percept guard' trace lines
#             (identifies the idle-desktop flagged tasks, proves the new BPF
#             paths pass the verifier)                                   ~1 min
#   hyst      sweeps n-lo 20 50 100 and t-lo-us 250 500 1000 (RUNS each)  ~20 min
#   budget    sweep budget-pct 10 25 50                                  ~10 min
#   base      eevdf, nice19 (and bpfland if built) on stress.sh          ~10 min
#   real      build_loop.sh, agent_loop.sh, fair.sh: eevdf vs percept    ~20 min
#   ablation  percept --no-infra-list on stress.sh (TAG=ablation)         ~3 min
#   chrome    run_chrome.sh eevdf then percept                            ~5 min
#   guard     focused-build check instructions (interactive)
# Env: RUNS (default 5), DURATION (30)
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RUNS="${RUNS:-5}"; export DURATION="${DURATION:-30}"
[ "$(id -u)" -eq 0 ] || { echo "run as root: sudo $0"; exit 1; }
[ -n "${SUDO_USER:-}" ] || { echo "run via sudo so build files stay owned by you"; exit 1; }
LOG="$ROOT/docs/progress/$(date +%Y-%m-%d)-gates.log"
say() { echo "[$(date +%H:%M:%S)] $*" | tee -a "$LOG"; }
need_disabled() {
  [ "$(cat /sys/kernel/sched_ext/state)" = disabled ] || { say "a sched_ext scheduler is loaded; stop it first"; exit 1; }
}

say "== build (as $SUDO_USER)"
sudo -u "$SUDO_USER" make -C "$ROOT" -s || { say "build failed"; exit 1; }

stage_load() {
  need_disabled
  say "== load: 30 s with --trace (load_once.sh captures trace_pipe itself)"
  "$ROOT/scripts/load_once.sh" 30 --trace 2>&1 | tee -a "$LOG" | tail -3
  local tr; tr="$(ls -td "$ROOT"/build/load-*/ | head -1)trace.log"
  say "guard transitions in $tr (count pid tgid comm):"
  grep 'scx_percept guard' "$tr" | sed 's/.*scx_percept guard //' | sort | uniq -c | tee -a "$LOG"
  say "transition lines: $(grep -c '^transition' "$(dirname "$tr")/sched.log")"
}

stage_hyst() {
  need_disabled
  say "== hysteresis sweeps (RUNS=$RUNS)"
  RUNS="$RUNS" "$ROOT/eval/sweep.sh" n-lo 20 50 100 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)' || return 1
  RUNS="$RUNS" "$ROOT/eval/sweep.sh" t-lo-us 250 500 1000 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)' || return 1
}

stage_budget() {
  need_disabled
  say "== budget sweep (RUNS=$RUNS)"
  RUNS="$RUNS" "$ROOT/eval/sweep.sh" budget-pct 10 25 50 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)'
}

stage_base() {
  need_disabled
  say "== baselines on stress.sh (RUNS=$RUNS)"
  "$ROOT/eval/run.sh" eevdf "$ROOT/eval/workloads/stress.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|eevdf)' || return 1
  "$ROOT/eval/run.sh" nice19 "$ROOT/eval/workloads/stress.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|nice19)' || return 1
  if [ -x "${BPFLAND:-$ROOT/third_party/scx/target/release/scx_bpfland}" ]; then
    "$ROOT/eval/run.sh" bpfland "$ROOT/eval/workloads/stress.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|bpfland)' || return 1
  else
    say "scx_bpfland not built (needs clang-19, see eval/README.md): skipped"
  fi
  "$ROOT/eval/run.sh" percept "$ROOT/eval/workloads/stress.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)'
}

stage_real() {
  need_disabled
  say "== realistic workloads (RUNS=$RUNS); start music in an UNFOCUSED player first for xruns"
  for w in build_loop agent_loop fair; do
    for s in eevdf percept; do
      "$ROOT/eval/run.sh" "$s" "$ROOT/eval/workloads/$w.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E "^(==|$s)" || return 1
    done
  done
}

stage_ablation() {
  need_disabled
  say "== ablation: --no-infra-list (RUNS=$RUNS)"
  TAG=ablation SCX_PERCEPT_ARGS=--no-infra-list "$ROOT/eval/run.sh" percept "$ROOT/eval/workloads/stress.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)'
}

stage_chrome() {
  need_disabled
  say "== Chrome frame time (3 runs each)"
  "$ROOT/eval/run_chrome.sh" eevdf 3 2>&1 | tee -a "$LOG" | tail -4 || return 1
  "$ROOT/eval/run_chrome.sh" percept 3 2>&1 | tee -a "$LOG" | tail -4
}

stage_guard() {
  cat <<EOF | tee -a "$LOG"
== guard check (manual, two terminals):
  T1:  sudo $ROOT/build/scx_percept --verbose        # focus follows the real window now
  T2 (focused):   cd $ROOT/third_party/scx && make -j12 ... or any big build; watch T1's
                  guard_flagged and state= columns; expect flags to rise, state to stay NORMAL.
  T2 (unfocused): click another window, rerun the build; guard_flagged should not rise.
  Paste the T1 stats lines into $LOG.
EOF
}

STAGES=("$@"); [ ${#STAGES[@]} -gt 0 ] || STAGES=(load hyst budget base real ablation chrome guard)
for st in "${STAGES[@]}"; do
  "stage_$st" || { say "stage $st failed; rerun with: sudo $0 $st ..."; exit 1; }
done
say "== plots"
sudo -u "$SUDO_USER" python3 "$ROOT/eval/plot.py" "$ROOT/eval/results/$(date +%Y-%m-%d).csv" "$ROOT/report/figs" "$ROOT/eval/results/logs/$(date +%Y-%m-%d)" 2>&1 | tee -a "$LOG"
say "done; results in eval/results/, log $LOG"

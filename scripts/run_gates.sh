#!/usr/bin/env bash
# scripts/run_gates.sh [STAGE...]   -- run as: sudo scripts/run_gates.sh
# Every remaining measurement that needs root, in order. Each stage appends to
# eval/results/<date>-gates.log and the usual eval/results files; a failing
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
# Not in the default list (run by name):
#   nlo50     percept --n-lo 50 on stress, build_loop, agent_loop (TAG=nlo50);
#             start music in an unfocused player first                    ~10 min
#   opt       tuned percept (n-lo 50 with budget 50 and 75) on stress, build,
#             agent; nice19 and SCHED_IDLE baselines on the workloads that
#             lack them                                                   ~30 min
#   opt2      exploratory, all at n-lo 50 budget 50: shorter background
#             slice under PRESSURE, lower t-hi (stress), higher t-hi
#             (build), budget 75 (agent)                                  ~15 min
#   chrome2   Chrome frame time, interleaved: eevdf, nice19, idle, percept,
#             percept n-lo 50 budget 50; CHROME_RUNS (6) rounds. Needs the
#             screen on and unlocked, so run it while you are still there ~20 min
#   night     UNATTENDED. Every line of eval/night_matrix.txt once per round
#             (30 s each), each round in a fresh random order, for ROUNDS (8)
#             rounds or until the next round would pass MAX_HOURS (8). A failed
#             run is logged and skipped; stray processes are cleaned up. Results:
#             eval/results/<NIGHT_LABEL>.csv (default <date>-night), machine
#             state per run in <NIGHT_LABEL>-env.csv.       ~50 min per round
# Env: RUNS (default 5), DURATION (30), ROUNDS, MAX_HOURS, NIGHT_LABEL, CHROME_RUNS,
#      NIGHT_MATRIX (matrix file for `night`; default eval/night_matrix.txt)
# The script holds a systemd sleep/idle inhibitor while it runs.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RUNS="${RUNS:-5}"; export DURATION="${DURATION:-30}"
[ "$(id -u)" -eq 0 ] || { echo "run as root: sudo $0"; exit 1; }
[ -n "${SUDO_USER:-}" ] || { echo "run via sudo so build files stay owned by you"; exit 1; }
# One date label for the whole invocation, so a run that crosses midnight
# keeps writing to the same files.
export SCX_EVAL_DATE="${SCX_EVAL_DATE:-$(date +%Y-%m-%d)}"
if [ -z "${SCX_INHIBITED:-}" ] && systemd-inhibit --what=sleep:idle:handle-lid-switch true 2>/dev/null; then
  exec systemd-inhibit --what=sleep:idle:handle-lid-switch --who=run_gates --why="scheduler measurements" \
    env SCX_INHIBITED=1 "$0" "$@"
fi
mkdir -p "$ROOT/eval/results"
LOG="$ROOT/eval/results/$SCX_EVAL_DATE-gates.log"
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

stage_nlo50() {
  need_disabled
  say "== percept --n-lo 50 (TAG=nlo50, RUNS=$RUNS); start music in an UNFOCUSED player first for xruns"
  for w in stress build_loop agent_loop; do
    TAG=nlo50 SCX_PERCEPT_ARGS="--n-lo 50" "$ROOT/eval/run.sh" percept "$ROOT/eval/workloads/$w.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)' || return 1
  done
}

# pc TAG WORKLOAD ARGS...: percept on one workload with extra args, rows tagged TAG
pc() {
  local tag="$1" w="$2"; shift 2
  say "-- percept $w [$tag]: $*"
  TAG="$tag" SCX_PERCEPT_ARGS="$*" "$ROOT/eval/run.sh" percept "$ROOT/eval/workloads/$w.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E '^(==|percept)'
}
# bl SCHED WORKLOAD: untagged baseline rows
bl() {
  say "-- $1 $2"
  "$ROOT/eval/run.sh" "$1" "$ROOT/eval/workloads/$2.sh" "$RUNS" 2>&1 | tee -a "$LOG" | grep -E "^(==|$1)"
}

stage_opt() {
  need_disabled
  say "== opt: tuned percept and missing baselines (RUNS=$RUNS)"
  pc nlo50-b50 stress     --n-lo 50 --budget-pct 50 || return 1
  pc nlo50-b75 stress     --n-lo 50 --budget-pct 75 || return 1
  pc nlo50-b50 build_loop --n-lo 50 --budget-pct 50 || return 1
  pc nlo50-b50 agent_loop --n-lo 50 --budget-pct 50 || return 1
  bl nice19 agent_loop || return 1
  bl nice19 build_loop || return 1
  bl idle stress       || return 1
  bl idle agent_loop   || return 1
}

stage_opt2() {
  need_disabled
  say "== opt2: exploratory, base n-lo 50 budget 50 (RUNS=$RUNS)"
  pc nlo50-b50-sbp5    stress     --n-lo 50 --budget-pct 50 --slice-bg-pressure-us 5000 || return 1
  pc nlo50-b50-thi1000 stress     --n-lo 50 --budget-pct 50 --t-hi-us 1000 || return 1
  pc nlo50-b50-thi4000 build_loop --n-lo 50 --budget-pct 50 --t-hi-us 4000 || return 1
  pc nlo50-b75         agent_loop --n-lo 50 --budget-pct 75 || return 1
}

stage_chrome2() {
  need_disabled
  local n="${CHROME_RUNS:-6}" r
  say "== chrome2: $n interleaved rounds of eevdf, nice19, idle, percept, percept n-lo 50 budget 50"
  for r in $(seq "$n"); do
    for c in "eevdf||" "nice19||" "idle||" "percept||" "percept|nlo50-b50|--n-lo 50 --budget-pct 50"; do
      IFS='|' read -r sched tag args <<< "$c"
      TAG="$tag" SCX_PERCEPT_ARGS="$args" "$ROOT/eval/run_chrome.sh" "$sched" 1 2>&1 | tee -a "$LOG" | grep -E '^(rejected|Chrome)' 
      cleanup_stray
    done
    say "chrome2 round $r/$n done"
  done
  say "frames: $ROOT/eval/results/$SCX_EVAL_DATE-frames.csv"
}

# After a failed or aborted run: nothing of ours may survive into the next one.
cleanup_stray() {
  pkill -INT -x scx_percept 2>/dev/null
  pkill -x stress-ng 2>/dev/null; pkill -x fg_probe 2>/dev/null; pkill -x bpftrace 2>/dev/null
  pkill -f 'bash .*eval/workloads/' 2>/dev/null
  pkill -f 'remote-debugging-port=9222' 2>/dev/null
  local i
  for i in $(seq 50); do
    [ "$(cat /sys/kernel/sched_ext/state)" = disabled ] && ! pgrep -x stress-ng >/dev/null && return 0
    sleep 0.2
  done
  pkill -KILL -x scx_percept 2>/dev/null; pkill -KILL -x stress-ng 2>/dev/null; sleep 2
  [ "$(cat /sys/kernel/sched_ext/state)" = disabled ]
}

# epoch,round,sched,workload,tag,probe,temp_c,freq_mhz,load1,pkg_throttle_count -- one line before each run
# (pkg_throttle_count is cumulative: a rise between two lines means the run in between was throttled)
env_line() {
  local t="" f z
  for z in /sys/class/thermal/thermal_zone*; do
    [ "$(cat "$z/type" 2>/dev/null)" = x86_pkg_temp ] && t=$(( $(cat "$z/temp") / 1000 ))
  done
  f=$(awk '{ s += $1; n++ } END { if (n) printf "%d", s / n / 1000 }' /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq 2>/dev/null)
  echo "$(date +%s),$1,$2,$3,$4,$5,$t,$f,$(cut -d' ' -f1 /proc/loadavg),$(cat /sys/devices/system/cpu/cpu0/thermal_throttle/package_throttle_count 2>/dev/null)"
}

stage_night() {
  need_disabled
  local rounds="${ROUNDS:-8}" max_s=$(( ${MAX_HOURS:-8} * 3600 )) label="${NIGHT_LABEL:-$SCX_EVAL_DATE-night}"
  local matrix="${NIGHT_MATRIX:-$ROOT/eval/night_matrix.txt}" out envf t0 r rs dur=0 ok=0 fail=0 n line sched w tag probe args pcg
  out="$ROOT/eval/results/$label.csv"; envf="$ROOT/eval/results/$label-env.csv"
  n=$(grep -v '^#' "$matrix" | grep -c '|')
  [ -f "$envf" ] || echo "epoch,round,sched,workload,tag,probe,temp_c,freq_mhz,load1,pkg_throttle_count" > "$envf"
  say "== night: $n configurations x up to $rounds rounds, budget ${MAX_HOURS:-8} h, results $out"
  say "autogroup=$(cat /proc/sys/kernel/sched_autogroup_enabled 2>/dev/null) cgroup=$(sed -n 's/^0:://p' /proc/self/cgroup)"
  say "governor=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null) kernel=$(uname -r) cpus=$(nproc)"
  t0=$(date +%s)
  for r in $(seq "$rounds"); do
    rs=$(date +%s)
    if [ $(( rs - t0 + dur )) -gt "$max_s" ]; then say "round $r would pass the time budget; stopping"; break; fi
    say "-- round $r/$rounds (ok=$ok failed=$fail so far)"
    while IFS='|' read -r -u 3 sched w tag probe args; do
      env_line "$r" "$sched" "$w" "$tag" "$probe" >> "$envf"
      pcg=""; case "$tag" in cg|cg-*) pcg=1 ;; esac
      if PROBE_CGROUP="$pcg" SCX_EVAL_DATE="$label" RUN_BASE=$(( r - 1 )) TAG="$tag" PROBE_ARGS="$probe" SCX_PERCEPT_ARGS="$args" \
           "$ROOT/eval/run.sh" "$sched" "$ROOT/eval/workloads/$w.sh" 1 < /dev/null >> "$LOG" 2>&1; then
        ok=$(( ok + 1 ))
      else
        fail=$(( fail + 1 )); say "FAILED round $r: $sched $w [$tag] probe=[$probe] (see log); continuing"
        cleanup_stray || { say "could not get back to a clean state; stopping"; return 1; }
      fi
    done 3< <(grep -v '^#' "$matrix" | grep '|' | shuf)
    dur=$(( $(date +%s) - rs ))
    say "round $r done in $(( dur / 60 )) min; rows so far: $(( $(cat "$out" 2>/dev/null | wc -l) - 1 ))"
  done
  say "night finished: ok=$ok failed=$fail, $(( ($(date +%s) - t0) / 60 )) min; $out"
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
plots=0
for st in "${STAGES[@]}"; do case "$st" in night|chrome2|guard) ;; *) plots=1 ;; esac; done
if [ "$plots" -eq 1 ] && [ -f "$ROOT/eval/results/$SCX_EVAL_DATE.csv" ]; then
  say "== plots"
  sudo -u "$SUDO_USER" python3 "$ROOT/eval/plot.py" "$ROOT/eval/results/$SCX_EVAL_DATE.csv" "$ROOT/report/figs" "$ROOT/eval/results/logs/$SCX_EVAL_DATE" 2>&1 | tee -a "$LOG"
fi
say "done; results in eval/results/, log $LOG"

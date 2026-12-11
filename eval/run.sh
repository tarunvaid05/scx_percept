#!/usr/bin/env bash
# eval/run.sh SCHED WORKLOAD RUNS   -- run as root (bpftrace, scheduler load)
#   SCHED    eevdf | nice19 | idle | bpfland | percept
#            (idle: EEVDF with the workload in SCHED_IDLE, all threads)
#   WORKLOAD eval/workloads/<name>.sh
# Appends rows to eval/results/<date>.csv:
#   sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,jain,tag
# jain = Jain's index over $WORK_METRIC.trees (fair.sh), empty for other workloads
# and keeps each run's scheduler log (stats + "transition" lines) under
# eval/results/logs/<date>/<sched>_<workload>_<run>[_<tag>].log
# Env: DURATION (s, default 30), SCX_PERCEPT_ARGS, TAG (extra column value, default "")
#      SCX_EVAL_DATE: label used in result file names instead of today's date
#                     (keeps an overnight run in one file across midnight)
#      PROBE_ARGS:    fg_probe "WORK_US SLEEP_US" (default "100 1000"); e.g.
#                     "4000 12667" is a frame-like task (4 ms of work at 60 Hz)
#      RUN_BASE:      added to the run number (interleaved rounds: one run per call)
#      PROBE_CGROUP=1: move the probe into its own cgroup, a sibling of the one
#                     this script (and so the workload) runs in. On a systemd
#                     desktop every app and terminal is its own scope with the
#                     cpu controller on, so this is what a foreground app in a
#                     different window from the build gets from EEVDF's group
#                     scheduling. Without it probe and workload share one group.
# A results file created by this version has six more columns after tag:
#   probe,fg_iters,late_p50,late_p95,late_p99,stretch_p99
# probe = PROBE_ARGS as WORK/SLEEP; fg_iters = bursts the probe completed;
# late_* and stretch_p99 (us) are measured by fg_probe itself (see fg_probe.c),
# so they do not depend on bpftrace. Older files keep their 12-column rows.
#      MIN_N (default 100): rows with fewer latency samples are rejected (exit 1)
# xruns is NA when PipeWire is unreachable (pw-top needs the desktop user's
# XDG_RUNTIME_DIR; under sudo it is derived from SUDO_UID).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCHED="$1"; WORKLOAD="$2"; RUNS="${3:-1}"
DURATION="${DURATION:-30}"
MIN_N="${MIN_N:-100}"
[ "$(id -u)" -eq 0 ] || { echo "run as root"; exit 1; }
if [ -z "${XDG_RUNTIME_DIR:-}" ] && [ -n "${SUDO_UID:-}" ] && [ -d "/run/user/$SUDO_UID" ]; then
  export XDG_RUNTIME_DIR="/run/user/$SUDO_UID"
fi
[ -x "$ROOT/build/fg_probe" ] || { echo "build first: make"; exit 1; }
[ "$(cat /sys/kernel/sched_ext/state)" = disabled ] || { echo "a sched_ext scheduler is already loaded"; exit 1; }
DAY="${SCX_EVAL_DATE:-$(date +%Y-%m-%d)}"
OUT="$ROOT/eval/results/$DAY.csv"
[ -f "$OUT" ] || echo "sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,jain,tag,probe,fg_iters,late_p50,late_p95,late_p99,stretch_p99" > "$OUT"
EXT=0; head -1 "$OUT" | grep -q late_p99 && EXT=1
# shellcheck disable=SC2206
PROBE_ARGV=(${PROBE_ARGS:-})
PROBE_LABEL="${PROBE_ARGV[0]:-100}/${PROBE_ARGV[1]:-1000}"
RUN_BASE="${RUN_BASE:-0}"
WNAME="$(basename "$WORKLOAD" .sh)"
TMP="$(mktemp -d /tmp/scx-eval.XXXXXX)"

xruns_now() {
  local out
  out="$(pw-top -b -n 1 2>/dev/null)" || { echo NA; return; }
  echo "$out" | awk '$1 ~ /^[RS]$/ && $9 ~ /^[0-9]+$/ { s += $9 } END { print s + 0 }'
}
xruns_delta() { if [ "$1" = NA ] || [ "$2" = NA ]; then echo NA; else echo $(( $2 - $1 )); fi; }
status=0

for i in $(seq "$RUNS"); do
  run=$((RUN_BASE + i))
  echo "== $SCHED $WNAME run $i/$RUNS"
  "$ROOT/build/fg_probe" "${PROBE_ARGV[@]}" 2> "$TMP/probe.err" &
  PROBE_PID=$!
  PROBE_CG=""
  if [ -n "${PROBE_CGROUP:-}" ]; then
    PROBE_CG="/sys/fs/cgroup$(dirname "$(sed -n 's/^0:://p' /proc/self/cgroup)")/scx-eval-probe.scope"
    mkdir -p "$PROBE_CG" && echo "$PROBE_PID" > "$PROBE_CG/cgroup.procs" \
      || { echo "cannot create probe cgroup $PROBE_CG"; kill "$PROBE_PID"; rm -rf "$TMP"; exit 1; }
    echo "probe cgroup: $(cat /proc/$PROBE_PID/cgroup) (workload: $(sed -n 's/^0:://p' /proc/self/cgroup))"
  fi
  export PROBE_PID WORK_PIDS="$TMP/work.pids" WORK_METRIC="$TMP/work.metric" SCHED_LOG="$TMP/sched.log" DURATION
  : > "$WORK_PIDS"; : > "$WORK_METRIC"; rm -f "$WORK_METRIC.trees"
  "$ROOT/eval/baselines.sh" start "$SCHED" || { kill "$PROBE_PID"; rm -rf "$TMP"; exit 1; }
  DURATION=$((DURATION + 5)) bash "$WORKLOAD" &
  WORK_SH=$!
  sleep 1
  if [ "$SCHED" = nice19 ]; then
    for p in $(cat "$WORK_PIDS"); do renice -n 19 -p "$p" >/dev/null 2>&1; done
    for p in $(cat "$WORK_PIDS"); do for c in $(pgrep -P "$p"); do renice -n 19 -p "$c" >/dev/null 2>&1; done; done
  fi
  if [ "$SCHED" = idle ]; then
    for p in $(cat "$WORK_PIDS"); do chrt -a -i -p 0 "$p" >/dev/null 2>&1; done
    for p in $(cat "$WORK_PIDS"); do for c in $(pgrep -P "$p"); do chrt -a -i -p 0 "$c" >/dev/null 2>&1; done; done
  fi
  x0=$(xruns_now)
  kill -USR1 "$PROBE_PID" 2>/dev/null   # probe self-measurement covers the same window as bpftrace
  timeout -s INT "$DURATION" bpftrace "$ROOT/eval/trace_latency.bt" "$PROBE_PID" 2>/dev/null \
    | python3 "$ROOT/eval/percentiles.py" "$PROBE_PID" > "$TMP/lat.csv"
  kill -USR2 "$PROBE_PID" 2>/dev/null
  x1=$(xruns_now)
  wait "$WORK_SH"
  sched_ok=0
  "$ROOT/eval/baselines.sh" stop "$SCHED" || sched_ok=1
  kill -TERM "$PROBE_PID" 2>/dev/null; wait "$PROBE_PID" 2>/dev/null
  [ -n "$PROBE_CG" ] && rmdir "$PROBE_CG" 2>/dev/null
  IFS=, read -r _ p50 p95 p99 n < "$TMP/lat.csv"
  n="${n:-0}"
  bg=$(cat "$WORK_METRIC" 2>/dev/null | head -1); bg="${bg:-0}"
  tr=$(grep -o 'transitions=[0-9]*' "$TMP/sched.log" 2>/dev/null | tail -1 | cut -d= -f2); tr="${tr:-0}"
  jain=""; [ -s "$WORK_METRIC.trees" ] && jain=$(python3 "$ROOT/eval/jain.py" < "$WORK_METRIC.trees")
  row="$SCHED,$WNAME,$run,$p50,$p95,$p99,$n,$bg,$tr,$(xruns_delta "$x0" "$x1"),$jain,${TAG:-}"
  if [ "$EXT" -eq 1 ]; then
    pv() { grep -o "$1=[0-9.]*" "$TMP/probe.err" 2>/dev/null | sed -n "${2}p" | cut -d= -f2; }
    # p50/p95/p99 appear twice on the late_us line: late first, stretch second
    row="$row,$PROBE_LABEL,$(pv iters 1),$(pv p50 1),$(pv p95 1),$(pv p99 1),$(pv p99 2)"
  fi
  if [ "$sched_ok" -ne 0 ]; then
    echo "rejected (scheduler was not running at the end of the run, see $TMP/sched.log): $row"
    status=1; TMP="$(mktemp -d /tmp/scx-eval.XXXXXX)"; continue
  fi
  if [ "$n" -lt "$MIN_N" ]; then
    echo "rejected (fg_n=$n < MIN_N=$MIN_N; bpftrace filter or probe not running): $row"
    status=1; continue
  fi
  echo "$row" | tee -a "$OUT"
  if [ -s "$TMP/sched.log" ]; then
    LOGDIR="$ROOT/eval/results/logs/$DAY"; mkdir -p "$LOGDIR"
    suffix=""; [ -n "${TAG:-}" ] && suffix="_$(echo "$TAG" | tr '/=' '--')"
    cp "$TMP/sched.log" "$LOGDIR/${SCHED}_${WNAME}_${run}${suffix}.log"
  fi
done
rm -rf "$TMP"
exit "$status"

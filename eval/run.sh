#!/usr/bin/env bash
# eval/run.sh SCHED WORKLOAD RUNS   -- run as root (bpftrace, scheduler load)
#   SCHED    eevdf | nice19 | bpfland | percept
#   WORKLOAD eval/workloads/<name>.sh
# Appends rows to eval/results/<date>.csv:
#   sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns
# Env: DURATION (s, default 30), SCX_PERCEPT_ARGS, TAG (extra column value, default "")
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCHED="$1"; WORKLOAD="$2"; RUNS="${3:-1}"
DURATION="${DURATION:-30}"
[ "$(id -u)" -eq 0 ] || { echo "run as root"; exit 1; }
[ -x "$ROOT/build/fg_probe" ] || { echo "build first: make"; exit 1; }
[ "$(cat /sys/kernel/sched_ext/state)" = disabled ] || { echo "a sched_ext scheduler is already loaded"; exit 1; }
OUT="$ROOT/eval/results/$(date +%Y-%m-%d).csv"
[ -f "$OUT" ] || echo "sched,workload,run,p50,p95,p99,fg_n,bg_throughput,transitions,xruns,tag" > "$OUT"
WNAME="$(basename "$WORKLOAD" .sh)"
TMP="$(mktemp -d /tmp/scx-eval.XXXXXX)"

xruns_now() { pw-top -b -n 1 2>/dev/null | awk '$1 ~ /^[RS]$/ && $9 ~ /^[0-9]+$/ { s += $9 } END { print s + 0 }'; }

for run in $(seq "$RUNS"); do
  echo "== $SCHED $WNAME run $run/$RUNS"
  "$ROOT/build/fg_probe" 2> "$TMP/probe.err" &
  PROBE_PID=$!
  export PROBE_PID WORK_PIDS="$TMP/work.pids" WORK_METRIC="$TMP/work.metric" SCHED_LOG="$TMP/sched.log" DURATION
  : > "$WORK_PIDS"; : > "$WORK_METRIC"
  "$ROOT/eval/baselines.sh" start "$SCHED" || { kill "$PROBE_PID"; rm -rf "$TMP"; exit 1; }
  DURATION=$((DURATION + 5)) bash "$WORKLOAD" &
  WORK_SH=$!
  sleep 1
  if [ "$SCHED" = nice19 ]; then
    for p in $(cat "$WORK_PIDS"); do renice -n 19 -p "$p" >/dev/null 2>&1; done
    for p in $(cat "$WORK_PIDS"); do for c in $(pgrep -P "$p"); do renice -n 19 -p "$c" >/dev/null 2>&1; done; done
  fi
  x0=$(xruns_now)
  timeout -s INT "$DURATION" bpftrace "$ROOT/eval/trace_latency.bt" "$PROBE_PID" 2>/dev/null \
    | python3 "$ROOT/eval/percentiles.py" "$PROBE_PID" > "$TMP/lat.csv"
  x1=$(xruns_now)
  wait "$WORK_SH"
  "$ROOT/eval/baselines.sh" stop "$SCHED"
  kill -TERM "$PROBE_PID" 2>/dev/null; wait "$PROBE_PID" 2>/dev/null
  IFS=, read -r _ p50 p95 p99 n < "$TMP/lat.csv"
  bg=$(cat "$WORK_METRIC" 2>/dev/null | head -1); bg="${bg:-0}"
  tr=$(grep -o 'transitions=[0-9]*' "$TMP/sched.log" 2>/dev/null | tail -1 | cut -d= -f2); tr="${tr:-0}"
  row="$SCHED,$WNAME,$run,$p50,$p95,$p99,$n,$bg,$tr,$(( x1 - x0 )),${TAG:-}"
  echo "$row" | tee -a "$OUT"
done
rm -rf "$TMP"

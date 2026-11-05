#!/usr/bin/env bash
# Agent-like background: bursts of many short processes (grep/sort over the
# scx tree) with $(nproc) parallel lanes for $DURATION s. Metric = bursts.
set -u
DURATION="${DURATION:-30}"; WORK_PIDS="${WORK_PIDS:-/dev/null}"; WORK_METRIC="${WORK_METRIC:-/dev/null}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
(
  end=$(( $(date +%s) + DURATION )); n=0
  while [ "$(date +%s)" -lt "$end" ]; do
    for i in $(seq "$(nproc)"); do
      ( grep -r "scx_bpf" "$ROOT/third_party/scx/scheds/include" | sort | wc -l >/dev/null ) &
    done
    wait; n=$((n+1))
  done
  echo "$n" > "$WORK_METRIC"
) &
P=$!
sleep 0.5
{ echo "$P"; pgrep -P "$P"; } > "$WORK_PIDS"
wait "$P"

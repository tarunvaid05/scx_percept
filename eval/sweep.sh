#!/usr/bin/env bash
# eval/sweep.sh PARAM VALUE...   (root)  e.g. eval/sweep.sh t-hi-us 500 1000 2000 4000
# Runs eval/run.sh percept $WORKLOAD $RUNS once per value with --PARAM VALUE,
# tagging rows "PARAM=VALUE". Env: WORKLOAD (default stress.sh), RUNS (5).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PARAM="$1"; shift
WORKLOAD="${WORKLOAD:-$ROOT/eval/workloads/stress.sh}"
RUNS="${RUNS:-5}"
for v in "$@"; do
  echo "== sweep $PARAM=$v"
  TAG="$PARAM=$v" SCX_PERCEPT_ARGS="--$PARAM $v" "$ROOT/eval/run.sh" percept "$WORKLOAD" "$RUNS" || exit 1
done

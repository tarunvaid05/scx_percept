#!/usr/bin/env bash
# Fairness within BACKGROUND: $TREES (default 4) independent process trees,
# each its own stress-ng instance with 2*nproc/TREES CPU workers, for
# $DURATION s. Writes every tree root to $WORK_PIDS, the summed bogo-ops/s to
# $WORK_METRIC and one bogo-ops/s line per tree to $WORK_METRIC.trees
# (eval/jain.py turns that into the CSV's jain column).
set -u
DURATION="${DURATION:-30}"; WORK_PIDS="${WORK_PIDS:-/dev/null}"; WORK_METRIC="${WORK_METRIC:-/dev/null}"
TREES="${TREES:-4}"
WORKERS=$(( $(nproc) * 2 / TREES )); [ "$WORKERS" -ge 1 ] || WORKERS=1
TMP="$(mktemp -d)"
pids=()
for t in $(seq "$TREES"); do
  # A bash wrapper per tree so each stress-ng (and its workers) is a distinct subtree.
  bash -c "exec stress-ng --cpu $WORKERS --timeout $DURATION --metrics-brief > '$TMP/$t.raw' 2>&1" &
  pids+=($!)
done
sleep 0.5
printf '%s\n' "${pids[@]}" > "$WORK_PIDS"
wait
# "stress-ng: metrc: [pid] cpu bogo-ops real usr sys bogo-ops/s(real) ..." -> $9
: > "$WORK_METRIC.trees"
for t in $(seq "$TREES"); do
  awk '$2 == "metrc:" && $4 == "cpu" && $9 ~ /^[0-9.]+$/ { print $9 }' "$TMP/$t.raw" | tail -1 >> "$WORK_METRIC.trees"
done
awk '{ s += $1 } END { printf "%.2f\n", s }' "$WORK_METRIC.trees" > "$WORK_METRIC"
rm -rf "$TMP"

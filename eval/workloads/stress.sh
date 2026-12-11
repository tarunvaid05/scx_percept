#!/usr/bin/env bash
# CPU saturation: $STRESS_WORKERS (default 2x nproc) stress-ng workers for $DURATION s.
# Writes background PIDs to $WORK_PIDS, bogo-ops to $WORK_METRIC.
set -u
DURATION="${DURATION:-30}"; WORK_PIDS="${WORK_PIDS:-/dev/null}"; WORK_METRIC="${WORK_METRIC:-/dev/null}"
stress-ng --cpu "${STRESS_WORKERS:-$(( $(nproc) * 2 ))}" --timeout "$DURATION" --metrics-brief >"$WORK_METRIC.raw" 2>&1 &
P=$!
sleep 0.5
{ echo "$P"; pgrep -P "$P"; } > "$WORK_PIDS"
wait "$P"
# "stress-ng: metrc: [pid] cpu bogo-ops real usr sys bogo-ops/s(real) ..." -> $9
awk '$2 == "metrc:" && $4 == "cpu" && $9 ~ /^[0-9.]+$/ { print $9 }' "$WORK_METRIC.raw" | tail -1 > "$WORK_METRIC"
rm -f "$WORK_METRIC.raw"

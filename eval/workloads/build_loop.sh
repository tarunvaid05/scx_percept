#!/usr/bin/env bash
# Compile-heavy background: parallel cc of the project's sources in a loop
# for $DURATION s. Metric = completed loop iterations.
set -u
DURATION="${DURATION:-30}"; WORK_PIDS="${WORK_PIDS:-/dev/null}"; WORK_METRIC="${WORK_METRIC:-/dev/null}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TMP="$(mktemp -d)"
(
  end=$(( $(date +%s) + DURATION )); n=0
  while [ "$(date +%s)" -lt "$end" ]; do
    for f in "$ROOT"/src/*.c; do
      cc -O2 -Wall -I "$ROOT/src" -I "$ROOT/third_party/libbpf/dest/include" -I "$ROOT/build" \
         -I "$ROOT/third_party/scx/scheds/include" -c "$f" -o "$TMP/$(basename "$f").o" 2>/dev/null &
    done
    wait; n=$((n+1))
  done
  echo "$n" > "$WORK_METRIC"
) &
P=$!
sleep 0.5
{ echo "$P"; pgrep -P "$P"; } > "$WORK_PIDS"
wait "$P"
rm -rf "$TMP"

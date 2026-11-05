#!/usr/bin/env bash
# Load scx_percept for a bounded time and capture evidence. Run as root:
#   sudo bash scripts/load_once.sh [seconds] [scheduler args...]
# Evidence lands in build/load-<timestamp>/ : sched.log, trace.log, state.log
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SECS="${1:-30}"; shift || true
OUT="$ROOT/build/load-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"
[ "$(id -u)" -eq 0 ] || { echo "run as root"; exit 1; }
[ -x "$ROOT/build/scx_percept" ] || { echo "build first: make"; exit 1; }

echo "== before: state=$(cat /sys/kernel/sched_ext/state)"
timeout -s INT 5 cat /sys/kernel/tracing/trace_pipe >/dev/null 2>&1 || true   # drain stale trace
timeout -s INT "$((SECS+5))" cat /sys/kernel/tracing/trace_pipe > "$OUT/trace.log" 2>&1 &
TP=$!

timeout -s INT "$SECS" "$ROOT/build/scx_percept" --verbose "$@" > "$OUT/sched.log" 2>&1 &
SP=$!
sleep 3
{
  echo "state=$(cat /sys/kernel/sched_ext/state)"
  echo "ops=$(cat /sys/kernel/sched_ext/root/ops 2>/dev/null)"
  echo "enable_seq=$(cat /sys/kernel/sched_ext/enable_seq)"
} | tee "$OUT/state.log"
wait $SP; wait $TP
echo "== after: state=$(cat /sys/kernel/sched_ext/state)" | tee -a "$OUT/state.log"
echo "== sched.log (last 5)"; tail -5 "$OUT/sched.log"
echo "== trace.log: $(grep -c 'scx_percept enqueue' "$OUT/trace.log") enqueue lines; first 3:"
grep -m3 'scx_percept enqueue' "$OUT/trace.log"
chown -R "${SUDO_UID:-0}:${SUDO_GID:-0}" "$OUT"
echo "evidence: $OUT"

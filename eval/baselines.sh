#!/usr/bin/env bash
# eval/baselines.sh start|stop SCHED   (SCHED: eevdf | nice19 | bpfland | percept)
# Env: PROBE_PID (percept marks it), WORK_PIDS (nice19 renices them),
#      SCX_PERCEPT_ARGS (extra args), SCHED_LOG (scheduler stdout).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ACTION="$1"; SCHED="$2"
PIDFILE="/tmp/scx-eval-sched.pid"
BPFLAND="${BPFLAND:-$ROOT/third_party/scx/target/release/scx_bpfland}"

case "$ACTION:$SCHED" in
  start:eevdf) ;;
  start:nice19)
    # applied by run.sh once workload PIDs exist (see renice there)
    ;;
  start:bpfland)
    [ -x "$BPFLAND" ] || { echo "scx_bpfland not built: see eval/README.md" >&2; exit 1; }
    "$BPFLAND" > "${SCHED_LOG:-/dev/null}" 2>&1 &
    echo $! > "$PIDFILE"
    ;;
  start:percept)
    args=()
    [ -n "${PROBE_PID:-}" ] && args+=(--mark-pid "$PROBE_PID")
    # shellcheck disable=SC2206
    args+=(${SCX_PERCEPT_ARGS:-})
    "$ROOT/build/scx_percept" "${args[@]}" > "${SCHED_LOG:-/dev/null}" 2>&1 &
    echo $! > "$PIDFILE"
    ;;
  stop:eevdf|stop:nice19) ;;
  stop:bpfland|stop:percept)
    if [ -f "$PIDFILE" ]; then
      kill -INT "$(cat "$PIDFILE")" 2>/dev/null
      for i in $(seq 50); do kill -0 "$(cat "$PIDFILE")" 2>/dev/null || break; sleep 0.1; done
      kill -KILL "$(cat "$PIDFILE")" 2>/dev/null
      rm -f "$PIDFILE"
    fi
    ;;
  *) echo "usage: $0 start|stop eevdf|nice19|bpfland|percept" >&2; exit 2 ;;
esac
if [ "$ACTION" = start ] && [ "$SCHED" != eevdf ] && [ "$SCHED" != nice19 ]; then
  for i in $(seq 30); do
    [ "$(cat /sys/kernel/sched_ext/state 2>/dev/null)" = enabled ] && exit 0
    kill -0 "$(cat "$PIDFILE")" 2>/dev/null || { echo "$SCHED exited early, see $SCHED_LOG" >&2; exit 1; }
    sleep 0.1
  done
  echo "$SCHED did not reach state=enabled" >&2; exit 1
fi
if [ "$ACTION" = stop ]; then
  for i in $(seq 30); do
    [ "$(cat /sys/kernel/sched_ext/state 2>/dev/null)" = disabled ] && break; sleep 0.1
  done
fi
exit 0

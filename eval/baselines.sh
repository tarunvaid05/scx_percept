#!/usr/bin/env bash
# eval/baselines.sh start|stop SCHED   (SCHED: eevdf | nice19 | idle | bpfland | percept)
# Env: PROBE_PID (percept marks it), WORK_PIDS (nice19 renices them),
#      SCX_PERCEPT_ARGS (extra args), SCHED_LOG (scheduler stdout).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ACTION="$1"; SCHED="$2"
# Root: /run (not world-writable /tmp); otherwise the user's runtime dir.
if [ -n "${SCX_EVAL_PIDFILE:-}" ]; then PIDFILE="$SCX_EVAL_PIDFILE"
elif [ "$(id -u)" -eq 0 ]; then PIDFILE="/run/scx-eval-sched.pid"
else PIDFILE="${XDG_RUNTIME_DIR:-/tmp}/scx-eval-sched.pid"; fi
BPFLAND="${BPFLAND:-$ROOT/third_party/scx/target/release/scx_bpfland}"

case "$ACTION:$SCHED" in
  start:eevdf) ;;
  start:nice19|start:idle)
    # applied by run.sh once workload PIDs exist (see renice/chrt there)
    ;;
  start:bpfland)
    [ -x "$BPFLAND" ] || { echo "scx_bpfland not built: see eval/README.md" >&2; exit 1; }
    "$BPFLAND" > "${SCHED_LOG:-/dev/null}" 2>&1 &
    echo $! > "$PIDFILE"
    ;;
  start:percept)
    # --no-focus: the terminal driving the workload must not become perceptible
    args=(--no-focus)
    [ -n "${PROBE_PID:-}" ] && args+=(--mark-pid "$PROBE_PID")
    # shellcheck disable=SC2206
    args+=(${SCX_PERCEPT_ARGS:-})
    "$ROOT/build/scx_percept" "${args[@]}" > "${SCHED_LOG:-/dev/null}" 2>&1 &
    echo $! > "$PIDFILE"
    ;;
  stop:eevdf|stop:nice19|stop:idle) ;;
  stop:bpfland|stop:percept)
    # The run is only valid if our scheduler was still loaded at the end
    # (an scx_error abort mid-run falls back to EEVDF silently).
    ops="$(cat /sys/kernel/sched_ext/root/ops 2>/dev/null || true)"
    if [ "$ops" != "$SCHED" ]; then
      echo "$SCHED not loaded at stop (ops='$ops', state=$(cat /sys/kernel/sched_ext/state 2>/dev/null))" >&2
      rc=1
    fi
    if [ -f "$PIDFILE" ]; then
      spid="$(cat "$PIDFILE")"
      kill -INT "$spid" 2>/dev/null
      for i in $(seq 50); do kill -0 "$spid" 2>/dev/null || break; sleep 0.1; done
      if kill -0 "$spid" 2>/dev/null; then
        echo "$SCHED (pid $spid) ignored SIGINT for 5 s, killing" >&2
        kill -KILL "$spid" 2>/dev/null
      fi
      rm -f "$PIDFILE"
    fi
    ;;
  *) echo "usage: $0 start|stop eevdf|nice19|idle|bpfland|percept" >&2; exit 2 ;;
esac
if [ "$ACTION" = start ] && [ "$SCHED" != eevdf ] && [ "$SCHED" != nice19 ] && [ "$SCHED" != idle ]; then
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
exit "${rc:-0}"

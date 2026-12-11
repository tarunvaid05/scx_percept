#!/usr/bin/env bash
# eval/run_chrome.sh SCHED RUNS   -- run as root via sudo from the desktop session
#   SCHED  eevdf | nice19 | idle | bpfland | percept
# Chrome frame time under the stress workload: launches google-chrome as the
# desktop user (SUDO_UID) showing eval/chrome/anim.html with the DevTools port
# open, then per run starts the scheduler (percept marks Chrome's whole process
# tree PERCEPTIBLE), the background workload, and eval/chrome/frames.py for
# DURATION s. Appends to eval/results/<date>-frames.csv (only when the
# scheduler was still loaded at the end of the run, else the row is rejected):
#   label,p50,p95,p99,n,long_frames        (label = SCHED-run<N>; ms)
# Env: DURATION (30), WORKLOAD (eval/workloads/stress.sh), PORT (9222),
#      SCX_PERCEPT_ARGS, KEEP_CHROME=1 to leave Chrome running afterwards,
#      TAG (appended to the label: SCHED-TAG-run<N>), SCX_EVAL_DATE (file label).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCHED="$1"; RUNS="${2:-1}"
DURATION="${DURATION:-30}"
WORKLOAD="${WORKLOAD:-$ROOT/eval/workloads/stress.sh}"
PORT="${PORT:-9222}"
[ "$(id -u)" -eq 0 ] || { echo "run as root (sudo) from the desktop session"; exit 1; }
[ -n "${SUDO_UID:-}" ] || { echo "SUDO_UID unset: run via sudo so Chrome can use your session"; exit 1; }
[ "$(cat /sys/kernel/sched_ext/state)" = disabled ] || { echo "a sched_ext scheduler is already loaded"; exit 1; }
USER_NAME="$(id -nu "$SUDO_UID")"
export XDG_RUNTIME_DIR="/run/user/$SUDO_UID"
OUT="$ROOT/eval/results/${SCX_EVAL_DATE:-$(date +%Y-%m-%d)}-frames.csv"
TMP="$(mktemp -d /tmp/scx-chrome.XXXXXX)"
chown "$SUDO_UID" "$TMP"

# Chrome as the desktop user, inheriting its Wayland/X11 session variables.
ENV_VARS=(XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR")
for v in DISPLAY WAYLAND_DISPLAY XAUTHORITY DBUS_SESSION_BUS_ADDRESS; do
  val="$(sudo -u "$USER_NAME" -i printenv "$v" 2>/dev/null || true)"
  [ -n "$val" ] && ENV_VARS+=("$v=$val")
done
sudo -u "$USER_NAME" env "${ENV_VARS[@]}" google-chrome \
  --user-data-dir="$TMP/profile" --no-first-run --remote-debugging-port="$PORT" \
  --new-window --window-size=1280,800 "file://$ROOT/eval/chrome/anim.html" > "$TMP/chrome.log" 2>&1 &
CHROME_SH=$!
for i in $(seq 100); do curl -sf "http://127.0.0.1:$PORT/json" >/dev/null 2>&1 && break; sleep 0.2; done
curl -sf "http://127.0.0.1:$PORT/json" >/dev/null 2>&1 || { echo "Chrome DevTools port $PORT not up, see $TMP/chrome.log"; kill "$CHROME_SH"; exit 1; }
# The browser process is the tree root (the one holding the debugging port).
CHROME_PID="$(pgrep -u "$SUDO_UID" -f "remote-debugging-port=$PORT" | sort -n | head -1)"
echo "chrome pid $CHROME_PID (tree marked perceptible under percept)"
sleep 2

status=0
for run in $(seq "$RUNS"); do
  echo "== chrome $SCHED run $run/$RUNS"
  export PROBE_PID="$CHROME_PID" WORK_PIDS="$TMP/work.pids" WORK_METRIC="$TMP/work.metric" SCHED_LOG="$TMP/sched.log" DURATION
  : > "$WORK_PIDS"; : > "$WORK_METRIC"
  "$ROOT/eval/baselines.sh" start "$SCHED" || { status=1; break; }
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
  # The row goes to a temp file first: it is appended to $OUT only once
  # baselines.sh stop confirms the scheduler was still loaded for the whole run.
  rm -f "$TMP/row.csv"
  python3 "$ROOT/eval/chrome/frames.py" --port "$PORT" --duration "$DURATION" --out "$TMP/row.csv" --label "$SCHED${TAG:+-$TAG}-run$run" || status=1
  wait "$WORK_SH"
  if "$ROOT/eval/baselines.sh" stop "$SCHED" && [ -s "$TMP/row.csv" ]; then
    if [ -s "$OUT" ]; then tail -n +2 "$TMP/row.csv" >> "$OUT"; else cat "$TMP/row.csv" > "$OUT"; fi
  else
    echo "rejected: scheduler was not running at the end of run $run (row not written)"; status=1
  fi
done
if [ -z "${KEEP_CHROME:-}" ]; then
  kill "$CHROME_PID" 2>/dev/null; wait "$CHROME_SH" 2>/dev/null
  rm -rf "$TMP"
else
  echo "Chrome left running (pid $CHROME_PID, profile $TMP/profile)"
fi
exit "$status"

#!/bin/bash
# scripts/frame_followup.sh -- one command for the frame-probe follow-up
# (eval/frame_matrix.txt, 22 configurations x 3 rounds, about 40 min).
# Asks for the sudo password once, then runs detached: safe to close an SSH session.
#   progress:  tail -f ~/frame-run.out
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LABEL="$(date +%F)-frame"
OUT="$HOME/frame-run.out"
[ "$(cat /sys/kernel/sched_ext/state)" = disabled ] || { echo "a sched_ext scheduler is loaded; stop it first"; exit 1; }
pgrep -f 'run_gates.sh' >/dev/null && { echo "run_gates.sh is already running"; exit 1; }
sudo NIGHT_MATRIX="$ROOT/eval/frame_matrix.txt" NIGHT_LABEL="$LABEL" ROUNDS=3 MAX_HOURS=1 \
  sh -c "cd '$ROOT' && setsid nohup scripts/run_gates.sh night > '$OUT' 2>&1 < /dev/null &" || exit 1
sleep 3
echo "started (load now: $(cut -d' ' -f1-3 /proc/loadavg)). First lines:"
head -5 "$OUT"
echo "progress: tail -f $OUT     result: $ROOT/eval/results/$LABEL.csv"

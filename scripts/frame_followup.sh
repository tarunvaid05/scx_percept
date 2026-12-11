#!/bin/bash
# scripts/frame_followup.sh -- one command for the frame-probe follow-up
# (eval/frame_matrix.txt, 22 configurations x 3 rounds, about 40 min, needs sudo).
# Safe over SSH: starts itself inside a detached tmux session named "frame".
#   scripts/frame_followup.sh          start
#   tmux attach -t frame               watch (Ctrl-b d to leave it running)
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LABEL="$(date +%F)-frame"
if [ -z "${TMUX:-}" ]; then
  [ "$(cat /sys/kernel/sched_ext/state)" = disabled ] || { echo "a sched_ext scheduler is loaded; stop it first"; exit 1; }
  sudo -v || exit 1
  tmux new-session -d -s frame "$0" || { echo "tmux session 'frame' already exists: tmux attach -t frame"; exit 1; }
  echo "started. load now: $(cut -d' ' -f1-3 /proc/loadavg)"
  echo "watch:  tmux attach -t frame      result: $ROOT/eval/results/$LABEL.csv"
  exit 0
fi
cd "$ROOT" || exit 1
sudo NIGHT_MATRIX="$ROOT/eval/frame_matrix.txt" NIGHT_LABEL="$LABEL" ROUNDS=3 MAX_HOURS=1 scripts/run_gates.sh night
echo "exit status $?; press Enter to close"; read -r _

# scx_percept demo video: script and shot list

Requirement (project.pdf 4.3): Zoom recording, 5 minutes maximum, showing
(1) a brief high-level description of the algorithm, (2) the workload, (3) the
scheduler running the workload. No code walkthrough, no detailed performance
analysis. The link goes in the report and must open without a permission request.

Target length: 4:40. The spoken script below is about 610 words.

## Recording setup

- Zoom: New Meeting, alone, Share Screen (whole desktop, not one window, because
  the demo depends on switching focus between windows), Record to the cloud.
  After upload: Recordings, Share, set "Anyone with the link", turn the passcode
  off, then open the link in a private browser window to confirm it plays.
- Terminal font 16 pt or larger. Close notifications.
- Run `sudo -v` in every root pane before recording so no password prompt appears.
- Spotify open and playing, not focused.
- One browser window with `eval/chrome/anim.html` open, as the "foreground app".
- Rehearse once end to end. The two measured runs take about 40 s each and cannot
  be sped up; talk over them.

### Screen layout

One tmux window, three panes, plus the browser window beside it:

```
+-----------------------------+------------------------------+
| A: scheduler                | browser: anim.html           |
|    (stats line every second)|                              |
+-----------------------------+                              |
| B: workload / measurements  |                              |
+-----------------------------+------------------------------+
| C: watch -n1 'cat /sys/kernel/sched_ext/state \            |
|      /sys/kernel/sched_ext/root/ops 2>/dev/null'           |
+------------------------------------------------------------+
```

Pane C stays on screen the whole time. It is the proof that the scheduler is
loaded (`enabled`, `percept`) and that it unloads cleanly (`disabled`).

### Two slides (any tool, or two images in a viewer)

Slide 1, the policy:

```
 signals (userspace daemon)            BPF scheduler
 --------------------------            ------------------------------------
 focused window  (GNOME ext, D-Bus) \
 audio streams   (PipeWire pw-dump)  >  class map: TGID -> PERCEPTIBLE / BACKGROUND
 INFRA list, kernel threads         /   children inherit at fork; stale after 5 s

            p95 wait of perceptible tasks >= 2 ms for 3 windows
        NORMAL  ------------------------------------------------>  PRESSURE
   one fair vruntime queue                               perceptible queue drained first
   perceptible: 4x weight, 1 ms slice                    perceptible wakeup preempts background
   background: 10 ms slice                               background: 75% token-bucket budget
                <------------------------------------------------   + 1 dispatch per 50 ms floor
            p95 wait < 0.5 ms for N_lo windows (10 ms each)
```

Slide 2, results: `report/figs/latency_by_sched.png` on top,
`report/figs/state_timeline.png` below.
The top plot is the Dec 11 night run, ten runs per box, percept at the shipped
defaults (`PLOT_PERCEPT_TAG=nlo50-b75 python3 eval/plot.py
eval/results/2026-12-11-night.csv report/figs`); `eevdf-cg` is EEVDF with the
probe in its own cgroup.

## Script

Times are cumulative. "SAY" is spoken; "DO" is what is on screen.

### 0:00 to 0:35  Problem and idea (slide 1)

DO: slide 1 full screen.

SAY: This is scx_percept, a sched_ext scheduler for a desktop. The problem is
that Linux's default scheduler, EEVDF, is fair: a background compile and the
window I am looking at get the same share, so under load the thing I am using
stutters. Other desktop schedulers guess which tasks are interactive from their
CPU behaviour. Mine is told directly. A small daemon reads two signals, the
focused window and the processes playing audio, and marks those process trees
perceptible. Everything else is background.

### 0:35 to 1:05  Two states (slide 1)

SAY: The scheduler has two states. In Normal it is close to fair: one queue,
with perceptible tasks getting a weight boost and a short slice. It measures how
long perceptible tasks wait to run. If the 95th percentile of that wait passes
two milliseconds for three windows in a row, it enters Pressure. In Pressure,
perceptible tasks get their own queue that is served first, they preempt
background work, and background work is limited to three quarters of the CPU, with a
floor so nothing starves. It leaves Pressure only after the wait has stayed low
for a while.

### 1:05 to 1:40  The signals, live

DO: pane A: `build/scx_percept --dry-run`. Click the browser, then the terminal,
then the browser. The printed `focus=` PID and perceptible set change each time.
Spotify is playing, so `audio=` is non-zero. Ctrl-C.

SAY: Here is the daemon alone, without loading anything. It prints the focused
process and the perceptible set. When I click the browser, focus moves to the
browser's process. When I click the terminal, it moves back. Spotify is playing
in the background and stays in the set because it owns an audio stream, even
though it is not focused.

### 1:40 to 2:20  Load the scheduler, apply the workload

DO: pane A: `sudo build/scx_percept --n-lo 50`. Pane C changes to `enabled` /
`percept`. Point at `state=NORMAL` in the stats line.
Pane B: `stress-ng --cpu 24 --timeout 150`, then immediately click the browser
window so the terminal running the workload is not the focused window.
Within a second pane A prints `transition ... state=PRESSURE` and
`budget_deferred` starts climbing.

SAY: Now I load it. The kernel reports sched_ext enabled and the scheduler name
is percept. The machine is idle, so the state is Normal. The workload is
stress-ng with twenty-four CPU workers on a twelve-thread machine, so it is
saturated two times over. The scheduler sees perceptible tasks waiting and
switches to Pressure. This counter is background dispatches that were held back
by the budget.

### 2:20 to 3:50  Measured comparison, live

DO: Ctrl-C stress-ng (pane B), Ctrl-C the scheduler (pane A); pane C shows
`disabled`. Then in pane B:

```
sudo eval/run.sh eevdf eval/workloads/stress.sh 1
sudo env SCX_PERCEPT_ARGS="--n-lo 50" eval/run.sh percept eval/workloads/stress.sh 1
```

Each prints one CSV row: `sched,workload,run,p50,p95,p99,fg_n,bg_throughput,...`.
Highlight the p95 and p99 columns of both rows, then `bg_throughput`.

SAY (during the first run): To measure it I use a probe process that sleeps for
a millisecond, wakes, and does a little work, like an interactive task. bpftrace
records how long each wakeup waits before it runs. This first run is the same
stress workload under the default scheduler, EEVDF, for thirty seconds.

SAY (first row appears): Under EEVDF the 95th percentile wait is about 3.5
milliseconds and the 99th about 5.

SAY (during the second run): Same workload, now with scx_percept loaded and the
probe marked perceptible. You can see the state go to enabled again.

SAY (second row appears): The 95th percentile is about 9 microseconds and the
99th about 33. That is more than a hundred times lower. The cost is in this
column: background throughput drops to about 87 percent of EEVDF's.

### 3:50 to 4:30  What the evaluation showed (slide 2)

DO: slide 2.

SAY: Over ten runs per configuration, taken overnight, the result holds on the
saturated workload and on a workload of short process bursts. The lower plot is
the scheduler's own state log. With the original exit setting it flipped
between states up to a hundred times in thirty seconds, and that flapping
caused the latency tail. Lengthening the exit hysteresis fixed it. The report
also covers where this design does not help. On steady load, stock EEVDF with
the foreground in its own cgroup, which a systemd desktop already gives each
application, reaches the same latency for free. The clear win is on bursts of
short processes: 33 microseconds at the 99th percentile against 220 for
SCHED_IDLE, for about a quarter of the background's throughput. An unsaturated
build gains nothing, a task that works four milliseconds per frame gets its
bursts stretched to almost eight, and Chrome's long frames
halve, from 0.66 to 0.31 percent, a small gain since EEVDF already holds 60
frames per second.

### 4:30 to 4:40  Clean exit

DO: pane C shows `disabled`.

SAY: When the scheduler exits, every task goes back to EEVDF. Thank you.

## Proposal coverage

Every item the proposal promised, and where the video or report accounts for it.

| Proposal item | Status | In the video | In the report |
|---|---|---|---|
| Motivation: agents plus Chrome on 6c/12t, fairness is the wrong goal | kept | 0:00 | Introduction |
| Focus signal (GNOME Shell extension over D-Bus) | built | 1:05 live | Design |
| Audio signal (PipeWire `pw-dump`) | built | 1:05 live | Design |
| Chrome visible-tab to renderer PID (stretch) | not done | not shown | Limitations |
| Class map by TGID, fork inheritance, 5 s staleness | built | slide 1 | Design |
| INFRA allow-list and kernel threads always perceptible | built | slide 1 | Design, ablation |
| CPU-bound guard, eight exhausted slices | built, changed: clears after four voluntary sleeps, not one | not shown | Design, guard section |
| Normal state: one vruntime queue, 4x boost, 1 ms / 10 ms slices | built | 0:35, 1:40 | Design |
| Pressure state: strict queue, preemption, rate limit | built | 0:35, 1:40 live | Design |
| Detector: p95 per 10 ms window, T_hi 2 ms, T_lo 0.5 ms, N_hi, N_lo | built | 0:35 | Design, sweeps |
| Token bucket 25%, 50 ms floor | built, changed: refilled by a BPF timer, not `ops.tick` | 1:40 (`budget_deferred`) | Design |
| Workload: `stress-ng` CPU hogs | done | 1:40, 2:20 live | Evaluation |
| Workload: scripted `claude -p` agent sessions | replaced by a scripted burst loop (`agent_loop.sh`) and a build loop | 3:50 mention | Evaluation |
| Workload: hidden-tab scenario | not done (depends on tab mapping) | not shown | Limitations |
| Music from an unfocused player | done | on screen throughout | Audio |
| Metric: wake-to-run p50/p95/p99 via bpftrace | done | 2:20 live | Table 1 |
| Metric: frame time from Chrome | done (rAF intervals over DevTools) | 3:50 mention | Frame time |
| Metric: input-to-paint | not measured | not shown | say so in Limitations |
| Metric: PipeWire xruns | done, inconclusive | not shown | Audio |
| Metric: background cost (bogo-ops, loop iterations) | done | 2:20 live | Table 1 |
| Metric: Jain's index among background trees | done | not shown | Fairness |
| Baseline: EEVDF | done | 2:20 live | Table 1 |
| Baseline: nice 19, SCHED_IDLE, separate cgroup | done (all workloads, ten runs) | 3:50 mention | Table 1 |
| Baseline: `scx_bpfland` | not measured (needs clang 19) | not shown | Setup, Limitations |
| Sweeps: T_hi, budget, N_lo | done (plus T_lo) | 3:50 mention | Sweeps |
| State-transition log | done | 3:50 slide 2 | Figure 1 |
| Ablation without INFRA list | done | not shown | Audio |
| Five runs per configuration, with spread | done | 3:50 | Evaluation |
| Expected: large p95/p99 reduction versus EEVDF | confirmed on saturated workloads | 2:20 | Table 1 |
| Expected: zero xruns | zero, but zero under EEVDF too | not shown | Audio |
| Expected: slowdown confined to Pressure windows | not confirmed: with N_lo=50 the scheduler stays in Pressure | 3:50 | Sweeps |

Items in the proposal that the report does not yet mention and should: input-to-paint
was not measured; the agent workload is a scripted loop rather than real `claude -p`
sessions; memory headroom was not controlled as the proposal said it would be.

## Before recording: check these

1. `build/scx_percept --dry-run` prints a changing `focus=` value when you switch
   windows. If it prints `focus=-1`, run `gnome-extensions info focus-dbus@cse506`
   and check that it is enabled.
2. With the scheduler loaded by hand, focus is live. If the terminal running
   `stress-ng` is the focused window, the workers inherit the perceptible class and
   the scheduler will not enter Pressure the same way. Click the browser right after
   starting the workload, as the script says.
3. The numbers spoken at 2:20 to 3:50 are from the December 10 runs. Read the actual
   values off the screen if they differ.
4. `/sys/kernel/sched_ext/state` reads `disabled` before each `eval/run.sh` call; the
   script refuses to start otherwise.

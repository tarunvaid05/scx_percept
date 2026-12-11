# Perception thresholds and foreground prioritisation in production schedulers

Research date: 2026-12-10. Scope: (a) human perception thresholds, (b) how Android, ChromeOS, macOS/iOS and Windows prioritise foreground work, (c) how jank, frame time and audio glitches are measured. Items marked HISTORICAL are superseded mechanisms. Items marked SECONDHAND are numbers taken from a later paper's summary of the original, because the original PDF could not be retrieved.

## 1. Perception thresholds: at what magnitude does scheduling delay become user-visible?

### Takeaway
The published thresholds sit between about 1 ms (direct-touch or stylus dragging in lab rigs) and 100 ms (the classic "feels instantaneous" limit); for ordinary desktop interaction the hard budgets are one display frame (16.7 ms at 60 Hz, 8.3 ms at 120 Hz) and one audio period (21.3 ms at PipeWire defaults). Scheduling delay measured in microseconds is not perceptible on its own; it matters once it reaches low single-digit milliseconds on a frame-critical or audio-critical thread, because a deadline miss costs a whole frame or period rather than the size of the overrun.

### Cited Findings

Classic response-time limits
- Nielsen's three limits, verbatim: "0.1 second is about the limit for having the user feel that the system is reacting instantaneously"; "1.0 second is about the limit for the user's flow of thought to stay uninterrupted"; "10 seconds is about the limit for keeping the user's attention focused on the dialogue." Taken from *Usability Engineering* (1993), citing Miller 1968 and Card et al. 1991. — [NN/g](https://www.nngroup.com/articles/response-times-3-important-limits/)
- Dan Luu disputes that under 100 ms is perceived as instantaneous, and states "people can perceive latencies down to 2 ms or less" for very simple tasks; he suggests comparing `sleep 0; echo` against `sleep 0.1; echo` in a terminal. — [danluu.com/input-lag](https://danluu.com/input-lag/)

Touch and stylus psychophysics
- Ng, Annett, Dietz, Gupta, Bischof (CHI 2014), using a 1 ms-capable stylus rig: "very low levels of latency could be discriminated, i.e., ~1 versus 2 milliseconds while dragging and ~7 versus 40 milliseconds while scribbling." Dragging JND: median 2 ms (range 2-7 ms) with a small box, median 6 ms (range 2-16 ms) with a larger box. Scribbling: median 40 ms (range 10-70 ms). "Approximately 63% of participants could discern between one and two milliseconds of delay." Method: PEST adaptive staircase, 75% expected probability. — [Ng et al. CHI 2014 (PDF)](https://iihm.imag.fr/coutrix/ens/M2-MoSIG-HiL/1stAssignment/JustNoticeableDifference/2556288.2557037_JND.pdf)
- The same paper recommends: "it may be reasonable to target latencies closer to 40 milliseconds for stylus-based experiences, instead of the 10 milliseconds recommended prior for touch-based tasks." — [Ng et al. CHI 2014 (PDF)](https://iihm.imag.fr/coutrix/ens/M2-MoSIG-HiL/1stAssignment/JustNoticeableDifference/2556288.2557037_JND.pdf)
- SECONDHAND (prior direct-touch work as summarised in Ng et al. 2014's related-work section): users "were unable to perceive latencies below six milliseconds (range 2 - 11 milliseconds)" when dragging; "the just-noticeable difference while perceiving the 'land-on' portion of the dragging event was found to be 64 milliseconds"; Anderson et al. found touch delays "of less than 580 milliseconds were acceptable to users" for reading, photo and web browsing; Miller estimated 100 ms acceptable for slow light-pen strokes. — [Ng et al. CHI 2014 (PDF)](https://iihm.imag.fr/coutrix/ens/M2-MoSIG-HiL/1stAssignment/JustNoticeableDifference/2556288.2557037_JND.pdf)
- Commercial end-to-end touch and stylus latency at the time was "65 - 120 milliseconds". — [Ng et al. CHI 2014 (PDF)](https://iihm.imag.fr/coutrix/ens/M2-MoSIG-HiL/1stAssignment/JustNoticeableDifference/2556288.2557037_JND.pdf)
- Citations confirmed for the two papers whose full text was not retrieved: Ng, Lepinski, Wigdor, Sanders, Dietz, "Designing for low-latency direct-touch input", UIST 2012, pp. 453-464, [doi:10.1145/2380116.2380174](https://researchr.org/publication/NgLWSD12/bibtex); Deber, Jota, Forlines, Wigdor, "How Much Faster is Fast Enough?", CHI 2015, pp. 1827-1836, [doi:10.1145/2702123.2702300](https://unpaywall.org/10.1145%2F2702123.2702300).

End-to-end latency of real machines (keypress to screen, high-speed camera)
- Method: 240 fps camera (4.167 ms resolution), 1000 fps for devices under 40 ms; "from when the key started moving until the screen finished updating"; rounded to 10 ms. — [danluu.com/input-lag](https://danluu.com/input-lag/)
- Results: Apple 2e 30 ms (1983); custom Haswell-E at 165 Hz 50 ms; ThinkPad 13 ChromeOS 70 ms; PowerSpec G405 Linux at 60 Hz 90 ms; MacBook Pro 2014 100 ms; PowerSpec G405 Linux 170 ms; PowerSpec G405 Windows 200 ms. — [danluu.com/input-lag](https://danluu.com/input-lag/)
- Refresh rate: a "90 ms improvement from going from 24 Hz to 165 Hz"; the data fit about 2.5 frames of latency regardless of refresh rate. — [danluu.com/input-lag](https://danluu.com/input-lag/)
- Andy Matuschak, quoted there on where the time goes: "the actual amount of work happening here is typically quite small. A few ms of CPU time"; the overhead is "periodic scanrates (input device, render server, display) imperfectly aligned" plus cross-process handoffs and locking. — [danluu.com/input-lag](https://danluu.com/input-lag/)

Frame deadlines
- Android: "your app must render frames in under 16ms to achieve 60 frames per second (fps)... If you are trying to achieve 90 fps, then this window drops to 11ms, and for 120 fps it's 8ms." — [Android Developers: slow rendering](https://developer.android.com/topic/performance/vitals/render)
- A miss is quantised to a whole frame: "If you overrun this window by 1ms, it doesn't mean that the frame is displayed 1ms late, but Choreographer drops the frame entirely." — [Android Developers: slow rendering](https://developer.android.com/topic/performance/vitals/render)

Scheduler-level tolerances stated by a platform vendor
- "An app's UI thread may be able to tolerate 1-2ms of jitter." "A random helper thread in an app can probably be delayed for many milliseconds without an issue." "Driver kthreads running as SCHED_FIFO may cause issues if they are runnable for 500us before running." — [AOSP: identifying jitter-related jank](https://source.android.com/docs/core/tests/debug/jank_jitter)
- A concrete dropped frame on Pixel: a UI-critical thread was runnable (not running) for 6.6 ms, which is two jiffies at CONFIG_HZ=300. — [AOSP: identifying jitter-related jank](https://source.android.com/docs/core/tests/debug/jank_jitter)
- With the top app's UI thread and RenderThread made SCHED_FIFO, traces showed "runnable times on the order of microseconds instead of milliseconds." — [AOSP: identifying jitter-related jank](https://source.android.com/docs/core/tests/debug/jank_jitter)

Audio periods
- PipeWire defaults: `default.clock.rate = 48000`, `default.clock.quantum = 1024`, `default.clock.min-quantum = 32`, `default.clock.max-quantum = 8192`, `default.clock.quantum-limit = 8192`. "The default clock rate determines the real time duration of the min/max/default quantums." — [pipewire.conf(5)](https://docs.pipewire.org/page_man_pipewire_conf_5.html)

### Inferences
- Period lengths computed from the PipeWire defaults: 1024/48000 = 21.3 ms (default), 32/48000 = 0.67 ms (minimum), 8192/48000 = 170.7 ms (maximum). An audio client that cannot be scheduled within one period underruns, so at default settings the scheduler has roughly 21 ms of slack; at a pro-audio quantum of 64-256 frames the slack is 1.3-5.3 ms.
- Rough perceptibility ladder for wake-up latency on a foreground thread: under 100 us is invisible; 100 us to 1 ms is invisible for desktop UI and for default-quantum audio; 1-2 ms is the jitter Android says a UI thread tolerates; 5-8 ms is enough to drop a frame at 120 Hz or at 60 Hz when the frame is already near budget; 16.7 ms and above guarantees a miss at 60 Hz; 100 ms and above is plainly visible in typing and clicking.
- The low-millisecond JNDs (1-6 ms) come from direct-manipulation dragging with a finger or stylus on purpose-built 1 ms hardware. A mouse-and-keyboard desktop at 60 Hz already carries 50-200 ms end-to-end (Luu), so a scheduler claim should be framed as "avoids added frame misses and tail latency", not "reaches the perceptual floor".
- A reduction in p99 wake-up latency from, say, 300 us to 50 us cannot be claimed as user-perceptible. A reduction that moves the tail from above a frame or audio period to below it can.

### Gaps
- The exact JND tables of Deber et al. CHI 2015 (tapping vs dragging, direct vs indirect) and Ng et al. UIST 2012 were not retrieved; tactuallabs.com now returns 404 for both PDFs. A search-result summary attributed a 64 ms tapping JND and a 20-100 ms tapping range to Jota et al. CHI 2013, but this was not verified against the paper.
- No authoritative definition of an xrun or statement of PipeWire's RT priority was retrieved: the PipeWire wiki and ArchWiki both blocked automated access. The pipewire.conf man page does not define xruns.
- No source was found that states a mouse-pointer or keyboard-typing JND on a conventional desktop (a 2017 paper, "Are 100 ms Fast Enough? Characterizing Latency Perception Thresholds in Mouse-Based Interaction", appeared in search results but was not read: https://link.springer.com/chapter/10.1007/978-3-319-58475-1_4).

## 2. Android: identifying and prioritising foreground work, and how jank is defined

### Takeaway
Android classifies processes by user visibility (top-app, foreground, background, system-background), then applies cpuset placement plus a frequency/utilisation boost (schedtune historically, uclamp now) through cgroup task profiles; real-time policy is reserved for SurfaceFlinger and audio. Jank is defined operationally as a frame whose actual present time differs from the predicted one, attributed per cause by FrameTimeline, and reported in the field as the share of frames over 16 ms and over 700 ms.

### Cited Findings

Classification and mechanism
- "Top app" is "the app that the user actually sees and interacts with"; "foreground" covers other apps that are part of the user experience (other screen regions, split screen); background is everything else. Reported from the Android/Mobile microconference at LPC 2016 (speakers Todd Kjos, Patrick Bellasi, Juri Lelli). — [LWN, "Scheduling for Android devices", 2016-11-15](https://lwn.net/Articles/706374/)
- Pixel (Snapdragon 821) placement: cpusets keep background tasks on the two slower CPUs; the top app and foreground tasks share one fast CPU and the top app gets the other fast CPU to itself. — [LWN 706374](https://lwn.net/Articles/706374/)
- HISTORICAL (schedtune, Android 7-era EAS kernels): a cgroup controller with "a single tunable knob, called schedtune.boost"; the top app got a 10% boost; foreground got "spread" placement without a boost; background and system threads got "pack" placement. The boost inflates expected load to raise CPU frequency; it does not change scheduling priority. — [LWN 706374](https://lwn.net/Articles/706374/)
- Current mechanism: Android 10 and higher use cgroups through task profiles defined in `task_profiles.json`, applied with `SetTaskProfiles`/`SetProcessProfiles` (Android 11+); `writepid` was deprecated in Android 12. — [AOSP: cgroup abstraction layer](https://source.android.com/docs/core/perf/cgroups)
- The AOSP `task_profiles.json` defines cpuset attributes for top-app, foreground, background and related groups, and exposes `cpu.uclamp.min`-style attributes on the cpu controller; older snapshots used a schedtune controller with a "top-app" path. — [AOSP task_profiles.json](https://android.googlesource.com/platform/system/core/+/main/libprocessgroup/profiles/task_profiles.json)
- Real-time policy: SCHED_FIFO was used (2016) by SurfaceFlinger, the audio pipeline and CPU-frequency threads; UI and render threads were not RT because of naive RT load balancing, the roughly 95% throttling limit and stability concerns. — [LWN 706374](https://lwn.net/Articles/706374/)
- `sys.use_fifo_ui=1` makes the top app's UI thread and RenderThread SCHED_FIFO. Warning in the doc: "NO CURRENTLY SHIPPING RT SCHEDULER IS CAPACITY-AWARE"; without capacity awareness startup performance fell about 30% because the UI thread moved from a 2.1 GHz big core to a 1.5 GHz little core. With a capacity-aware RT balancer: equivalent bulk performance and a 10-15% reduction in 95th and 99th percentile frame times. — [AOSP: identifying jitter-related jank](https://source.android.com/docs/core/tests/debug/jank_jitter)
- Kernel tick matters: CONFIG_HZ=100 gives a 10 ms jiffy so load balancing may take about 20 ms; recent Nexus/Pixel devices shipped CONFIG_HZ=300; workqueues are always SCHED_OTHER and "a single workqueue could be delayed up to 7ms if the device was under load." — [AOSP: identifying jitter-related jank](https://source.android.com/docs/core/tests/debug/jank_jitter)

Jank definition and measurement
- "A frame is said to be janky if the time the frame was presented on screen does not match the predicted present time given by the scheduler." — [Perfetto: FrameTimeline](https://perfetto.dev/docs/data-sources/frametimeline)
- FrameTimeline is a SurfaceFlinger module that requires "Android 12(S) or higher". It gives each app an expected-timeline and an actual-timeline track; SQL tables are `expected_frame_timeline_slice` and `actual_frame_timeline_slice` (with a `jank_type` column). — [Perfetto: FrameTimeline](https://perfetto.dev/docs/data-sources/frametimeline)
- Jank types: None; AppDeadlineMissed ("The app ran longer than expected causing a jank."); BufferStuffing; SurfaceFlingerCpuDeadlineMissed; SurfaceFlingerGpuDeadlineMissed; DisplayHAL; PredictionError; Unknown. — [Perfetto: FrameTimeline](https://perfetto.dev/docs/data-sources/frametimeline)
- Field metrics: "Slow frames: UI frames that take longer than 16ms to render." "Frozen frames: UI frames that take longer than 700ms to render." Rendering time above 5 s is an ANR. — [Android vitals: slow rendering](https://developer.android.com/google/play/vitals/render); [Android Developers: slow rendering](https://developer.android.com/topic/performance/vitals/render)
- Systrace thread states used to attribute jank to the scheduler: sleeping, runnable ("it can run, but isn't picked by the scheduler to run yet"), running, uninterruptible sleep. "Earlier versions of Android have more frequent scheduling problems that aren't the app's fault." — [Android Developers: slow rendering](https://developer.android.com/topic/performance/vitals/render)
- Tracing overhead to keep in mind: each trace marker "adds roughly 10µs of overhead". — [Android Developers: slow rendering](https://developer.android.com/topic/performance/vitals/render)

### Inferences
- Android's design is the closest production analogue to a focus-aware Linux desktop scheduler: user-space (ActivityManager) knows the focused app, and the kernel receives that knowledge as cgroup membership. The equivalent on a Linux desktop is the compositor's focused-window PID plus PipeWire's client list.
- Android boosts unconditionally and restricts background statically (cpusets). Throttling background work only when foreground wake-up latency rises is a different, feedback-driven policy; nothing found in Android's public documentation does that.
- "Runnable time of the UI thread" is the scheduler-attributable component of jank. A Linux scheduler evaluation can report the same quantity (runqueue wait of compositor and focused-client threads) and relate it to the frame budget.

### Gaps
- No Google-published number for how much the top-app boost or cpusets reduce janky-frame percentage was found; the LWN report says EAS matched or beat Qualcomm's QHMP "on almost all metrics" without reproducing figures.
- Current uclamp values for top-app in AOSP (the numeric `uclamp.min`) and the Android vitals percentage thresholds for "excessive" slow or frozen frames were not confirmed from the pages fetched.
- The mapping of RenderThread nice values and the current status of `sys.use_fifo_ui` on shipping Pixels was not verified.

## 3. ChromeOS and Chrome: scheduler work for UI responsiveness and the metrics used

### Takeaway
ChromeOS sorts Chrome threads into urgent, normal and non-urgent classes and renderers into foreground and background cgroups, and applies CPU shares, nice values, a 20% `uclamp.min` and little-core cpusets accordingly. Its scheduler changes are judged on key-press/input latency, dropped-frame percentage and page-load time, first in lab tests and then in field trials.

### Cited Findings

Mechanism
- Thread classes: urgent (display, compositing, low-latency real-time audio), non-urgent (background, utility, resource-efficient), normal (the rest). — [ChromiumOS kernel scheduler reference](https://chromium.org/chromium-os/developer-library/reference/kernel/kernel-scheduler)
- Renderers are placed in a `foreground` or `background` CPU cgroup depending on visibility; on tab switch Chrome moves the whole renderer process; foreground gets more CPU shares (no numbers given). — [ChromiumOS kernel scheduler reference](https://chromium.org/chromium-os/developer-library/reference/kernel/kernel-scheduler)
- big.LITTLE: non-urgent threads are confined to little cores by cpuset; urgent threads may run anywhere. — [ChromiumOS kernel scheduler reference](https://chromium.org/chromium-os/developer-library/reference/kernel/kernel-scheduler)
- uclamp: Chrome sets per-task clamps with `sched_setattr(2)`; the cgroup clamp comes from the board's `model.yaml`, default 20%; urgent Chrome threads default to `uclamp.min` of 20%; `effective_clamp = min(cgroup_clamp, task_clamp)`. — [ChromiumOS kernel scheduler reference](https://chromium.org/chromium-os/developer-library/reference/kernel/kernel-scheduler)
- "UI and input threads run with a nice value of -8." — [Youssef Esmat, LKML, 2023-10-09](https://lkml.iu.edu/hypermail/linux/kernel/2310.1/01999.html)

Published results
- Core scheduling (merged in v5.14): "core scheduling showed big improvements in key press latency and page load times" in "user-driven field trial tests"; no figures in the post. Authors Jesse Barnes, Joel Fernandes, Brian Geffon, 2022-03-28. — [chromeos.dev](https://chromeos.dev/en/posts/improving-chromeos-performance-with-core-scheduling)
- Joel Fernandes's 2020 per-thread core scheduling RFC reported that it cut keypress latency in Google Docs from 150 ms to 50 ms on a Pixelbook (as summarised in search results; message not read in full). — [LKML](https://lkml.iu.edu/hypermail/linux/kernel/2005.2/07097.html)
- EEVDF vs slice length, ChromeOS "input latency test" with `perf sched latency` (Esmat, 2023): EEVDF 1.5 ms slice: 226 ms, 1,084,694 switches, avg sched latency 1.139 ms, max 408.397 ms. EEVDF 6.0 ms slice: 178 ms, 892,306 switches, avg 1.145 ms, max 354.344 ms. "EVDF" (no eligibility) 6.0 ms slice: 112 ms, 134,200 switches, avg 2.610 ms, max 374.888 ms. He notes it is "very expensive to interrupt UI threads". — [LKML](https://lkml.iu.edu/hypermail/linux/kernel/2310.1/01999.html)
- OSPM 2024: on Google Meet and Google Docs workloads measured by input latency and percentage of dropped frames, stock EEVDF "performed worse than CFS"; quadrupling the base slice (which "defaults to 1.5ms for a two-core machine") restored parity; removing eligibility was estimated to beat CFS by about 30%. In a field deployment the variant "outperformed CFS in page-load speed" and in almost all UI input latency metrics (key, mouse, touch pressed); gesture-scrolling latency remained a regression. — [LWN, OSPM 2024 part 1](https://lwn.net/Articles/981371/)
- OSPM 2023: switching from CFS to EEVDF increased latency on every test on a two-core machine and dropped frames rose (as summarised in search results). — [LWN, OSPM 2023 part 1](https://lwn.net/Articles/934142/)

Chrome's own metrics
- Latency: "the time between when an event happens and when the screen is updated directly in response to that event". Dropped frames: "The ratio between the number of dropped/skipped frames for a particular interaction" and the number of expected screen updates, "a 'lower-is-better' metric". "Jank during an interaction is defined as a change in the throughput for consecutive frames." — [Chromium graphics metrics definitions](https://chromium.googlesource.com/chromium/src/+/a7f3967921b2960c9e901b027cbefd2536715615/docs/speed/graphics_metrics_definitions.md)
- UMA histogram names include `Graphics.Smoothness.PercentDroppedFrames3` and `Graphics.Smoothness.95pctPercentDroppedFrames_1sWindow` (95th percentile over a 1-second sliding window). — [Chromium dropped_frame_counter.cc](https://chromium.googlesource.com/chromium/src/+/refs/tags/96.0.4653.0/cc/metrics/dropped_frame_counter.cc)
- Known weakness: a plain percentage is "unable to distinguish between consistent 33ms frames and the occasional very slow frame among a lot of fast frames." — [web-vitals-feedback thread](https://groups.google.com/g/web-vitals-feedback/c/DYFDMOKFaCI)
- Interaction to Next Paint: "An INP below or at 200 milliseconds means a page has good responsiveness"; above 500 ms is poor; assessed at "the 75th percentile of page loads recorded in the field"; counts clicks, taps and key presses (not scrolling or hovering); decomposes into input delay, processing duration, presentation delay; it is the successor to First Input Delay. — [web.dev/articles/inp](https://web.dev/articles/inp)

### Inferences
- The Esmat table is direct evidence that mean scheduler wake-up latency is a poor proxy for interactive quality: the configuration with the worst average sched latency (2.610 ms) had nearly the best input-latency result (112 ms), because fewer preemptions of UI threads mattered more than fast wake-ups. A perceptibility-aware scheduler should therefore report an application-level metric (input-to-frame latency, dropped frames) alongside wake-up latency, not wake-up latency alone.
- ChromeOS's accepted improvement sizes are large in absolute terms (150 ms to 50 ms keypress; 226 ms to 112 ms in the input test). These are tens of milliseconds, well above the frame budget, which is why they could be presented as user-visible.
- ChromeOS relies on Chrome annotating its own threads. A scheduler that infers importance from window focus and audio clients, without application cooperation, is doing something ChromeOS does not need to do, and its misclassification rate becomes an evaluation question in its own right.

### Gaps
- Numeric `cpu.shares` and nice values per Chrome thread class are not in the public doc.
- The ChromeOS tast test names and exact definitions of its input-latency and tab-switch metrics (for example `Event.Latency.*`, tab-switch histograms) were not found.
- The core scheduling field trial has no published sample size or effect size.

## 4. macOS/iOS and Windows: QoS classes, App Nap, foreground boost, MMCSS, EcoQoS

### Takeaway
Apple asks applications to declare intent through four QoS classes and adds App Nap for invisible, inaudible apps; Windows infers QoS from window focus, visibility and audibility, boosts the foreground process and input-receiving threads, and gives registered multimedia threads elevated priorities with a reserved share for everything else. Both treat "in focus", "visible" and "audible" as the signals of user-perceptible work, and Linux is now discussing an Apple-style QoS API.

### Cited Findings

Apple
- QoS classes: User-interactive ("Work that is interacting with the user, such as operating on the main thread, refreshing the user interface, or performing animations... Work is virtually instantaneous"); User-initiated ("nearly instantaneous, such as a few seconds or less"); Utility ("a few seconds to a few minutes", typically with a progress bar); Background ("indexing, synchronizing, and backups... minutes or hours"). — [Apple Energy Efficiency Guide for iOS Apps](https://developer.apple.com/library/archive/documentation/Performance/Conceptual/EnergyGuide-iOS/PrioritizeWorkWithQoS.html)
- "The system uses QoS information to adjust priorities such as scheduling, CPU and I/O throughput, and timer latency." "Optimally, run your app at a QoS level of utility or lower at least 90% of the time when user activity is not occurring." — [Apple Energy Efficiency Guide for iOS Apps](https://developer.apple.com/library/archive/documentation/Performance/Conceptual/EnergyGuide-iOS/PrioritizeWorkWithQoS.html)
- App Nap candidates: "It isn't the foreground app; It hasn't recently updated content in the visible portion of a window; It isn't audible; It hasn't taken any IOKit power management or NSProcessInfo assertions; It isn't using OpenGL". Measures: priority reduction, timer throttling, I/O throttling. "The preceding measures do not necessarily save energy. They primarily reduce a non-foreground app's impact on other apps." — [Apple Energy Efficiency Guide for Mac Apps: App Nap](https://developer.apple.com/library/archive/documentation/Performance/Conceptual/power_efficiency_guidelines_osx/AppNap.html)

Windows
- Foreground boost: "When a process that uses NORMAL_PRIORITY_CLASS is brought to the foreground, the scheduler boosts the priority class of the process associated with the foreground window, so that it is greater than or equal to the priority class of any background processes." "When a window receives input, such as timer messages, mouse messages, or keyboard input, the scheduler boosts the priority of the thread that owns the window." Boosts apply only to base priorities 0-15 and decay "by one level each time the thread completes a time slice". Page updated 2025-07-16. — [Microsoft Learn: Priority Boosts](https://learn.microsoft.com/en-us/windows/win32/procthread/priority-boosts)
- Quantum stretching (`Win32PrioritySeparation`): Windows 2000-era documentation says the default value 2 gives shorter, variable intervals in which foreground threads get three times the processor time of background threads; a common mapping for 0x26 is 18 foreground vs 6 background quantum units. Sources disagree on exact tick values and Server uses a fixed 12-tick quantum. Treat exact numbers as HISTORICAL/unverified for Windows 11. — [Microsoft archive blog "Master your quantum"](https://learn.microsoft.com/en-us/archive/blogs/embedded/master-your-quantum); [HPI Windows Internals course slides](https://osm.hpi.de/bs/2007/Slides/Unit04/4.5_AdvancedScheduling.pdf)
- QoS levels (page updated 2025-12-09): High ("Windowed applications that are in the foreground and in focus, or audible"); Medium (visible but not in focus; also the foreground app after a period of user inactivity on battery, added "Ge 2025.05"); Low (not visible or audible; on battery uses efficient frequency and efficient cores); Utility (background services, Windows 11 22H2); Eco (explicitly tagged, "Always selects most efficient CPU frequency and schedules to efficient cores", Windows 11); Media and Deadline (tagged by MMCSS, Windows 10 2004). — [Microsoft Learn: Quality of Service](https://learn.microsoft.com/en-us/windows/win32/procthread/quality-of-service)
- Classification rules: window state In Focus = High, Visible = Medium, Minimized or Fully Occluded = Low; "Processes which are determined to be playing audio are HighQoS"; "Processes which directly own a window (or are descendants of window owning processes)" inherit the classification. "While scheduling priority remains the main metric by which the system determines which thread to schedule next, QoS can influence core selection and processor power management." — [Microsoft Learn: Quality of Service](https://learn.microsoft.com/en-us/windows/win32/procthread/quality-of-service)
- Benchmarking caveat from Microsoft: the user-inactivity feature "should be disabled when testing on battery... Automated tests lacking user input may trigger this feature, lowering QoS and skewing results." — [Microsoft Learn: Quality of Service](https://learn.microsoft.com/en-us/windows/win32/procthread/quality-of-service)
- MMCSS: threads register with `AvSetMmThreadCharacteristics`; default tasks are Audio, Capture, Distribution, Games, Playback, Pro Audio, Window Manager. `SystemResponsiveness` "determines the percentage of CPU resources that should be guaranteed to low-priority tasks. For example, if this value is 20, then 20% of CPU resources are reserved for low-priority tasks." Priority bands: High 23-26 (Pro Audio), Medium 16-22 ("part of the application that is in the foreground"), Low 8-15, and 1-7 for threads that "have used their quota of CPU resource". Priority depends in part on "whether the application is in the foreground". — [Microsoft Learn: MMCSS](https://learn.microsoft.com/en-us/windows/win32/procthread/multimedia-class-scheduler-service)

Linux follow-on
- LPC 2025: Qais Yousef (with John Stultz, Steven Rostedt, Vincent Guittot) proposed a per-thread QoS API modelled on Apple's four classes, mapping each to time slice, policy, cpufreq ramp-up multiplier and uclamp. Interactive classes get shorter slices; background gets longer slices and yields to anything more important. A request for "user interactive" from an app that is not in the foreground (signalled by the desktop environment or cgroups) could be capped at "utility". No measurements were reported. — [LWN, 2026-01-13](https://lwn.net/Articles/1051982/)

### Inferences
- The signal set "focused window + audible + descendants of the window-owning process" is exactly what Windows documents for its QoS classification. A Linux scheduler that boosts the focused window, audio clients and their process trees can cite Windows as production precedent for the classification rule, and Android and App Nap for the foreground/background split.
- Windows and App Nap restrict background work statically or by power state. Throttling background work only when measured foreground latency degrades is not described in any of the vendor documents read; that conditional element is the part to present as the design contribution, and it needs its own evidence (background throughput retained when the foreground is healthy).
- MMCSS's `SystemResponsiveness` (20% reserved for low-priority work) is a production example of a starvation guard paired with a priority boost. A comparable guarantee, and a test that demonstrates it, would answer the obvious objection to focus-based boosting.
- Microsoft's warning about automated tests without user input is a methodological point that carries over: synthetic focus and input must be generated in a benchmark, or a focus-aware scheduler will behave as if the user were absent.

### Gaps
- No vendor-published measurement of how much foreground boost, QoS classes or App Nap improve responsiveness was found; the documents describe mechanisms only.
- Apple timer-coalescing parameters and the OS X version that introduced App Nap were not confirmed from the page fetched.
- Current Windows 11 quantum lengths for foreground vs background threads were not found in first-party documentation.

## 5. Academic work on interactive and desktop scheduling

### Takeaway
The literature converges on two points: CPU-usage heuristics cannot separate modern interactive and multimedia programs from batch work, and the convincing evaluations show an application-level symptom (frame loss, multi-second pauses) appearing under a background load on the stock scheduler and disappearing under the new one. The successful designs either track user I/O directly (Etsion et al.) or take per-application specifications (Redline).

### Cited Findings

Etsion, Tsafrir, Feitelson, "Desktop Scheduling: How Can We Know What the User Wants?" (NOSSDAV 2004)
- Argument: "playing a movie in parallel with a heavy background job usually leads to poor graphical results, as these jobs are indistinguishable in terms of CPU usage." Proposal: identify interactive and multimedia applications "by directly quantifying the I/O between an application and the user (keyboard, mouse, and screen activity)". — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf)
- Setup: 664 MHz Pentium 3, Linux 2.4.8, XFree86 4.1, clock raised from 100 Hz to 1,000 Hz. Workloads: Emacs and OpenOffice (typing at about 8 characters per second), MPlayer, Xine, Quake III, CPU-bound "stressors", a Linux kernel compile. — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf)
- Baseline failure: Xine needs about 40% of the CPU; "when 4 stressors are present, each gets about 15% of the CPU, and Xine only gets about 20% (half of what it needs), thereby causing the frame rate to drop by a bit more than 50%." — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf)
- CPU-pattern metrics fail: percent of context switches that are voluntary: Emacs 99.6, OpenOffice 99.1, MPlayer 98.5, Xine 83.1, Quake (user) 14.3, Quake (demo) 1.2, kernel make 81.6, stressor 0.5. Quake looks like a stressor and Xine looks like kernel-make. — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf)
- Mechanism: the X server is instrumented as a "meta-device"; it estimates the visible screen area changed by each of seventeen graphical X requests, reports per-process totals to the kernel once a second, and notifies the kernel immediately when a client that has not recently had input receives some. Input recency matters more than event count. — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf)
- Result: with the HuC scheduler Xine and X are "identified as the focus of attention" and keep their CPU share "regardless of the number of stressors. As a result the frame loss rate remains negligible" (0 to 10 stressors). Metric: frame-loss percentage and CPU share vs number of stressors. — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf)
- Journal version: "Process prioritization using output production: Scheduling for multimedia", ACM TOMCCAP 2(4), November 2006. — [HUJI PDF](https://www.cse.huji.ac.il/~feit/papers/HuCsched06TOMCCAP.pdf)

Redline (Yang, Liu, Berger, Kaplan, Moss, OSDI 2008)
- Interactive tasks are declared in `/etc/spec/spec.tab`; the mplayer entry `/usr/bin/mplayer:Iact:5:30:IR:-:-` "reserves 5 ms out of each 30 ms." Tasks without a specification are best-effort. Load is sampled once per second over a four-second window; admission control and revocation keep reservations feasible. — [Redline, OSDI 2008](https://www.usenix.org/legacy/event/osdi08/tech/full_papers/yang/yang_html/redline.html)
- Evaluation metric: mplayer frame rate over time for a 25 f/s video, plus time-to-usable and blocking time. Each experiment ran 30 times with mean and standard deviation. — [Redline, OSDI 2008](https://www.usenix.org/legacy/event/osdi08/tech/full_papers/yang/yang_html/redline.html)
- Numbers: a 50-task fork bomb on Linux drops mplayer's frame rate "nearly to zero"; under a 2,000-task bomb Redline dips briefly to 20 f/s. Under 4 x 300 MB memory bombs Linux playback is "so erratic that movie is unwatchable" while Redline has one disruption under 3 seconds; Firefox takes more than 4 minutes to become usable on Linux vs 30 seconds on Redline. vim `fsync()` under disk writes: mean 28 s on Linux vs 2.5 s. Worst-case scheduler overhead 0.54% of running time. Headline: "reducing application pauses by up to two orders of magnitude." — [Redline, OSDI 2008](https://www.usenix.org/legacy/event/osdi08/tech/full_papers/yang/yang_html/redline.html)
- The paper states that a kernel compile makes mplayer unwatchable on standard Linux while Redline keeps it responsive (as summarised in search results of the abstract). — [USENIX abstract page](https://www.usenix.org/conference/osdi-08/redline-first-class-support-interactivity-commodity-operating-systems)

ULE (Roberson, BSDCon 2003)
- "An interactivity score is computed from the relationship between the sleep time and run time. If the sleep time exceeds the run time, the interactivity score is the ratio of sleep to run time scaled to half the interactive score range." "A threshold on the interactivity score is set and threads which score below this threshold are marked as interactive." Interactive threads go on the current queue for "a very low latency response". — [Roberson, "ULE: A Modern Scheduler for FreeBSD"](https://www.usenix.org/legacy/event/bsdcon03/tech/full_papers/roberson/roberson.pdf)
- The paper names the failure mode of the heuristic itself: "If the threshold is set too low, expensive interactive applications such as graphical editors, web browsers, and office suites would not be marked as interactive. If it is set too high, compilers, scientific applications, periodic tasks etc. would be marked interactive." — [Roberson, BSDCon 2003](https://www.usenix.org/legacy/event/bsdcon03/tech/full_papers/roberson/roberson.pdf)

Flautner et al.
- Flautner, Uhlig, Reinhardt, Mudge, "Thread Level Parallelism and Interactive Performance of Desktop Applications", ASPLOS 2000, pp. 129-138: argues that interactive applications must respond to user events within human perception bounds rather than maximise throughput. Flautner's 2001 Michigan dissertation defines "interactive episodes" delimited by X server events with begin and end timestamps. (From search-result summaries; full text not read.) — [ASPLOS 2000 bibliographic entry](https://bibtex.github.io/ASPLOS-2000-FlautnerURM.html); [Flautner dissertation PDF](https://tnm.engin.umich.edu/wp-content/uploads/sites/353/2017/12/krisf.pdf)

### Inferences
- Etsion et al. is the direct ancestor of a focus-and-audio-aware scheduler: same diagnosis (CPU heuristics cannot see what the user cares about), same remedy (take the signal from the display server). Their signal was X request volume and input recency; the modern equivalent is the compositor's focus state and PipeWire's active streams. Their limitation carries over too: they note DRI/OpenGL output bypassed their X instrumentation.
- Redline's and Etsion's evaluations share a template worth copying: (1) a fixed interactive workload with a known required rate, (2) a swept background load (0 to 10 stressors; fork bomb; kernel compile), (3) an application-level metric plotted against load, (4) a stock-scheduler baseline that visibly fails, (5) an overhead figure. Redline's repetition count (30 runs with standard deviation) is a useful bar.
- The effect sizes that these papers present as meaningful are qualitative transitions (frame loss from over 50% to negligible; pauses from minutes to seconds), not percentage improvements in a latency percentile.
- ULE's own caveat shows why sleep/run heuristics misfire on browsers and compilers; that is a citable motivation for using explicit focus and audio signals instead.

### Gaps
- Endo, Wang, Chen, Seltzer, "Using Latency to Evaluate Interactive System Performance" (OSDI 1996) could not be retrieved (USENIX legacy URLs returned 404 and the Harvard copy returned HTML). Its thresholds and method are not recorded here.
- SMART (Nieh and Lam, SOSP 1997) was seen only as a reference in Etsion et al.; it was not read.
- The Flautner 50 ms perception threshold could not be confirmed; no number from that paper is recorded.
- The numeric ULE interactivity threshold (often given as 30) was not confirmed from the 2003 paper or current source.

## 6. AI coding agents and background builds sharing a desktop

### Takeaway
No published measurement of AI-coding-agent workloads interfering with interactive desktop use was found. The nearest evidence is the long-standing kernel-compile-versus-interactive-task experiment (Etsion 2004, Redline 2008) and recent sched_ext work that uses kernel builds as an interferer, mostly for server workloads.

### Cited Findings
- Kernel compilation is used as the canonical batch interferer in Etsion et al. (a "complete compilation of the Linux kernel") and in Redline's headline experiment. — [NOSSDAV 2004 PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf); [Redline abstract](https://www.usenix.org/conference/osdi-08/redline-first-class-support-interactivity-commodity-operating-systems)
- MorphSched (arXiv preprint, Zhejiang University, 2026; not peer reviewed, and the PDF still contains unfilled ACM template placeholders) evaluates LLM-generated sched_ext schedulers against EEVDF on 120 machine/workload/interferer configurations, using p99 latency of Redis, Nginx and memcached with interferers that include CPU stress, memory stress, compression (pigz) and a repeated Linux kernel build. These are server workloads, not desktop interaction. — [arXiv 2611.08509](https://arxiv.org/pdf/2611.08509)
- A developer blog argues that desktop stutter appears when foreground work competes with builds, browsers and containers, and that CPU pressure (tasks waiting to run) is more informative than CPU usage; it proposes an eBPF tool on scheduler tracepoints that correlates wake-up latency spikes with processes and cgroups. Anecdotal, no dataset. — [omid.dev, 2026-06-04](https://omid.dev/2026/06/04/building-a-tiny-linux-app-to-explain-desktop-stutter/)
- A proof-of-concept post on pacing batch work with sched_ext proposes measuring p95/p99 latency of an interactive control workload alongside the batch workload. — [dev.to](https://dev.to/xsub/pacing-batch-workloads-with-linux-schedext-an-engineering-poc-2chf)
- Community documentation describes scx_lavd as prioritising latency-sensitive tasks and a CachyOS scheduler profile aimed at builds alongside interactive use, without benchmark data for that scenario. — [linuxprofessional.ie](https://linuxprofessional.ie/article.php?slug=sched-ext-custom-cpu-schedulers-ebpf); [CachyOS wiki](https://wiki.cachyos.org/configuration/sched-ext/)

### Inferences
- An "AI agent in the background" claim has no prior measurement to lean on, so it must be established by the project's own experiment. The defensible framing is that agent workloads are a new instance of the classic batch interferer (parallel compiles, test runs, indexers, many short-lived processes), for which there is 20 years of precedent, and then to characterise how they differ (burstiness, process-tree fan-out, I/O mix) with a recorded trace.
- Because agents spawn deep process trees from a terminal, a scheduler that boosts the focused window's process tree faces a specific hazard: if the agent runs in the focused terminal, its builds inherit the boost. Whether and how that case is handled is something reviewers will ask, and the literature offers no ready answer.

### Gaps
- No peer-reviewed or vendor measurement of coding-agent workloads degrading desktop responsiveness was found. No characterisation of agent workload shape (concurrency, duty cycle) was found either.
- Whether scx_lavd, scx_bpfland or similar schedulers publish desktop-under-build numbers was not checked in depth.

## 7. How success is measured: metric, workload, and what counts as meaningful

### Takeaway
Credible evaluations pair an application-level, deadline-based metric (dropped or janky frame percentage, input-to-display latency, frame rate over time, audio underruns) with a controlled background load and a stock baseline, and report tails or threshold-exceedance rather than means. Improvements are treated as meaningful when they cross a perceptual or deadline boundary, typically tens of milliseconds of input latency or a visible change in frame loss.

### Cited Findings

| System / paper | Metric | Workload | Reported improvement | Source |
|---|---|---|---|---|
| Etsion et al. 2004 | Frame-loss %, CPU share | Xine movie + 0-10 CPU stressors | Frame rate down more than 50% at 4 stressors on Linux; "negligible" loss with HuC | [PDF](https://www.cs.huji.ac.il/~feit/papers/HuCpri04NOSSDAV.pdf) |
| Redline 2008 | mplayer f/s over time, time-to-usable, blocking time; 30 runs | fork bombs, memory bombs, disk I/O, kernel compile | Pauses cut "by up to two orders of magnitude"; fsync 28 s to 2.5 s; overhead 0.54% | [USENIX](https://www.usenix.org/legacy/event/osdi08/tech/full_papers/yang/yang_html/redline.html) |
| Android RT UI threads | 95th/99th percentile frame time | UI benchmarks on Pixel | 10-15% lower p95/p99 frame times | [AOSP](https://source.android.com/docs/core/tests/debug/jank_jitter) |
| Android FrameTimeline / vitals | Janky frame (present time differs from prediction); frames over 16 ms and over 700 ms | Field and trace | Definitions only | [Perfetto](https://perfetto.dev/docs/data-sources/frametimeline); [vitals](https://developer.android.com/google/play/vitals/render) |
| ChromeOS core scheduling | Key-press latency, page-load time | Field trial; Google Docs on Pixelbook | Keypress 150 ms to 50 ms (RFC, per search summary); "big improvements" (blog, no figures) | [LKML](https://lkml.iu.edu/hypermail/linux/kernel/2005.2/07097.html); [chromeos.dev](https://chromeos.dev/en/posts/improving-chromeos-performance-with-core-scheduling) |
| ChromeOS EEVDF tuning | Input latency test result, dropped-frame %, `perf sched latency` | Google Meet, Google Docs; then field | 226 ms to 112 ms; about 30% better than CFS estimated | [LKML](https://lkml.iu.edu/hypermail/linux/kernel/2310.1/01999.html); [LWN](https://lwn.net/Articles/981371/) |
| Chrome | Percent dropped frames (plus p95 over 1 s windows); INP at p75 | Field (UMA, CrUX) | INP good at or below 200 ms, poor above 500 ms | [Chromium](https://chromium.googlesource.com/chromium/src/+/a7f3967921b2960c9e901b027cbefd2536715615/docs/speed/graphics_metrics_definitions.md); [web.dev](https://web.dev/articles/inp) |
| Dan Luu | End-to-end keypress-to-photon, high-speed camera | Terminal keypress | 30-200 ms across machines | [danluu.com](https://danluu.com/input-lag/) |
| Ng et al. 2014 | JND by adaptive staircase (PEST, 75%) | Stylus dragging, scribbling | 2-6 ms dragging, 40 ms scribbling | [PDF](https://iihm.imag.fr/coutrix/ens/M2-MoSIG-HiL/1stAssignment/JustNoticeableDifference/2556288.2557037_JND.pdf) |

- Peter Zijlstra's guidance on choosing a slice for latency-critical threads: set it from the 95th-percentile length of the longest activation on the critical path, read from trace data (per search-result summary of the thread). — [LKML](https://lkml.iu.edu/hypermail/linux/kernel/2310.2/01116.html)
- Windows cautions that automated tests lacking user input can trigger inactivity QoS demotion and skew results. — [Microsoft Learn](https://learn.microsoft.com/en-us/windows/win32/procthread/quality-of-service)
- Percent-dropped-frames hides outliers; Chrome added a 95th-percentile-over-1-second-window variant. — [web-vitals-feedback](https://groups.google.com/g/web-vitals-feedback/c/DYFDMOKFaCI); [Chromium source](https://chromium.googlesource.com/chromium/src/+/refs/tags/96.0.4653.0/cc/metrics/dropped_frame_counter.cc)

### Inferences

Which claims a perceptibility-aware Linux desktop scheduler can credibly make, and the evidence each needs:

- Claim: "keeps the focused application's frames on schedule while a build runs." Credible, with strong precedent (Etsion, Redline, Android). Evidence: compositor or client frame-presentation timestamps giving dropped or late frame percentage and p95/p99 frame time at the display's refresh period, across a sweep of background load, against EEVDF and at least one latency-oriented sched_ext scheduler. A stock baseline that visibly degrades is necessary; if EEVDF does not miss frames under the chosen load, there is nothing to claim.
- Claim: "prevents audio glitches under load." Credible only if xruns are counted directly (PipeWire's own error counters) at a stated quantum. At the default 1024/48000 quantum the budget is about 21 ms, and PipeWire's data thread normally runs with real-time priority, so a fair-class scheduler change may show no difference; the claim is more testable at small quanta or for the non-RT client threads that feed the graph.
- Claim: "reduces input latency." Credible only with an input-to-display measurement (synthetic input event to presented frame, or a camera). Wake-up latency of the focused thread is supporting evidence, not the claim itself; the Esmat data show the two can move in opposite directions.
- Claim: "lower wake-up latency for foreground threads." Easily shown but only meaningful to users when the tail is expressed against a deadline: fraction of wake-ups exceeding 1-2 ms (Android's UI-thread tolerance), 8.3 ms and 16.7 ms. Sub-millisecond improvements should be reported as mechanism validation, not as perceptible benefit.
- Claim: "does not penalise background work unless the foreground is suffering." This is the distinctive part of the design and has no direct precedent in the vendor mechanisms read. Evidence: background throughput (build time) with the scheduler vs baseline when the foreground is idle or healthy, and the size and duration of throttling when it engages; plus a starvation bound analogous to MMCSS's 20% reservation.
- Claim: "classifies the right tasks." Windows uses the same focus/visible/audible/descendant rule, which supports the choice of signals. Evidence still needed: behaviour when the heavy workload is itself a descendant of the focused window (build launched from the focused terminal or IDE), and on focus changes.
- Claims to avoid: reaching perceptual thresholds from the touch literature (1-6 ms JNDs come from specialised direct-touch hardware); general statements about AI-agent workloads beyond the specific traces measured; any "feels smoother" statement without a frame or input metric.

What counts as a meaningful improvement in this literature: a change that crosses a deadline or perceptual boundary (frame loss going from tens of percent to near zero; input latency changing by tens of milliseconds; pauses going from seconds to none), reported with repetitions and variance, and accompanied by the cost (overhead under 1% in Redline; background throughput retained).

### Gaps
- No single agreed benchmark for Linux desktop interactivity under load was identified; each paper built its own. Whether a standard tool exists for Wayland frame-timing capture comparable to FrameTimeline was not researched.
- No source quantifies the smallest change in dropped-frame percentage that users notice.
- Endo et al. (OSDI 1996), which is the standard citation for "measure latency, not throughput" and for threshold-exceedance reporting, could not be retrieved and should be read directly before it is cited.

# scx_percept first load, 2026-11-04 19:50 (scripts/load_once.sh 30)

## /sys/kernel/sched_ext while loaded
state=enabled
ops=percept
enable_seq=1
== after: state=disabled

## scheduler stdout (last 5 of 30 lines)
state=NORMAL enq_percept=0 enq_bg=11308 transitions=0 guard_flagged=0 budget_deferred=0
state=NORMAL enq_percept=0 enq_bg=11484 transitions=0 guard_flagged=0 budget_deferred=0
state=NORMAL enq_percept=0 enq_bg=11751 transitions=0 guard_flagged=0 budget_deferred=0
state=NORMAL enq_percept=0 enq_bg=12078 transitions=0 guard_flagged=0 budget_deferred=0
EXIT: unregistered from user space

## trace_pipe: 12517 enqueue lines in 30 s, first 5
          <idle>-0       [002] d.s61 601813.976841: bpf_trace_printk: scx_percept enqueue pid=363
           snapd-3071    [006] d..51 601813.979657: bpf_trace_printk: scx_percept enqueue pid=395
   kworker/u48:6-432981  [010] d..51 601813.979687: bpf_trace_printk: scx_percept enqueue pid=510
          <idle>-0       [002] d.s61 601813.980840: bpf_trace_printk: scx_percept enqueue pid=363
   kworker/u48:6-432981  [010] d..51 601813.981022: bpf_trace_printk: scx_percept enqueue pid=79

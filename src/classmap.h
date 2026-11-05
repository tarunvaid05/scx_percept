/* SPDX-License-Identifier: GPL-2.0 */
/* Userspace side of the BPF class_map (key tgid, value struct class_entry). */
#ifndef __CLASSMAP_H
#define __CLASSMAP_H

#include "scx_percept.h"

/* CLOCK_MONOTONIC in ns: same clock as bpf_ktime_get_ns() on the BPF side. */
__u64 monotonic_now_ns(void);

/* Insert or refresh @tgid with class @cls stamped at @now_ns. 0 on success. */
int classmap_set(int map_fd, __u32 tgid, __u32 cls, __u64 now_ns);

/* Remove @tgid. 0 on success or if absent. */
int classmap_clear(int map_fd, __u32 tgid);

#endif

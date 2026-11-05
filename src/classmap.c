/* SPDX-License-Identifier: GPL-2.0 */
#include <errno.h>
#include <time.h>
#include <bpf/bpf.h>
#include "classmap.h"

__u64 monotonic_now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (__u64)ts.tv_sec * 1000000000ULL + (__u64)ts.tv_nsec;
}

int classmap_set(int map_fd, __u32 tgid, __u32 cls, __u64 now_ns)
{
	struct class_entry e = { .cls = cls, .set_ns = now_ns };

	return bpf_map_update_elem(map_fd, &tgid, &e, BPF_ANY);
}

int classmap_clear(int map_fd, __u32 tgid)
{
	int ret = bpf_map_delete_elem(map_fd, &tgid);

	if (ret < 0 && errno == ENOENT)
		return 0;
	return ret;
}

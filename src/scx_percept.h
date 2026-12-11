/* SPDX-License-Identifier: GPL-2.0 */
/*
 * scx_percept: shared definitions for the BPF scheduler and the userspace
 * loader. Must compile in both worlds: no includes beyond fixed-width
 * integer types.
 */
#ifndef __SCX_PERCEPT_H
#define __SCX_PERCEPT_H

#ifndef __VMLINUX_H__
#include <linux/types.h>
#endif

enum percept_class {
	CLASS_BACKGROUND = 0,
	CLASS_PERCEPTIBLE = 1,
};

enum percept_state {
	STATE_NORMAL = 0,
	STATE_PRESSURE = 1,
};

/* value of class_map, key = tgid */
struct class_entry {
	__u32 cls;
	__u64 set_ns;
};

struct percept_cfg {
	__u64 slice_percept_ns;
	__u64 slice_bg_ns;
	__u64 slice_bg_pressure_ns;
	__u32 weight_boost;
	__u64 t_hi_ns;
	__u64 t_lo_ns;
	__u32 n_hi;
	__u32 n_lo;
	__u64 window_ns;
	__u32 budget_pct;
	__u64 floor_ns;
	__u64 stale_ns;
	__u32 guard_slices;
	__u32 guard_clear_slices;
};

struct percept_stats {
	__u64 nr_enq_percept;
	__u64 nr_enq_bg;
	__u64 nr_transitions;
	__u64 state;
	__u64 nr_guard_flagged;
	__u64 nr_budget_deferred;
};

/* Defaults from the design spec. */
#define DEF_SLICE_PERCEPT_NS		1000000ULL	/* 1 ms */
#define DEF_SLICE_BG_NS			10000000ULL	/* 10 ms */
#define DEF_SLICE_BG_PRESSURE_NS	20000000ULL	/* 20 ms */
#define DEF_WEIGHT_BOOST		4U
#define DEF_T_HI_NS			2000000ULL	/* 2 ms */
#define DEF_T_LO_NS			500000ULL	/* 0.5 ms */
#define DEF_N_HI			3U
#define DEF_N_LO			50U
#define DEF_WINDOW_NS			10000000ULL	/* 10 ms */
#define DEF_BUDGET_PCT			75U
#define DEF_FLOOR_NS			50000000ULL	/* 50 ms */
#define DEF_STALE_NS			5000000000ULL	/* 5 s */
#define DEF_GUARD_SLICES		8U
#define DEF_GUARD_CLEAR_SLICES		4U

#define PERCEPT_CFG_DEFAULTS {						\
	.slice_percept_ns = DEF_SLICE_PERCEPT_NS,			\
	.slice_bg_ns = DEF_SLICE_BG_NS,					\
	.slice_bg_pressure_ns = DEF_SLICE_BG_PRESSURE_NS,		\
	.weight_boost = DEF_WEIGHT_BOOST,				\
	.t_hi_ns = DEF_T_HI_NS,						\
	.t_lo_ns = DEF_T_LO_NS,						\
	.n_hi = DEF_N_HI,						\
	.n_lo = DEF_N_LO,						\
	.window_ns = DEF_WINDOW_NS,					\
	.budget_pct = DEF_BUDGET_PCT,					\
	.floor_ns = DEF_FLOOR_NS,					\
	.stale_ns = DEF_STALE_NS,					\
	.guard_slices = DEF_GUARD_SLICES,				\
	.guard_clear_slices = DEF_GUARD_CLEAR_SLICES,			\
}

/*
 * Static INFRA allow-list: comms whose tasks are always PERCEPTIBLE. Kernel
 * comm is TASK_COMM_LEN (16) bytes, NUL-terminated, so names longer than 15
 * chars are compared truncated (mutter-x11-frames -> mutter-x11-fram).
 */
#define PERCEPT_COMM_LEN 16
#define PERCEPT_NR_INFRA 8
static const char percept_infra_comms[PERCEPT_NR_INFRA][PERCEPT_COMM_LEN] = {
	"pipewire", "pipewire-pulse", "wireplumber", "gnome-shell",
	"Xwayland", "dbus-daemon", "dbus-broker", "mutter-x11-fram",
};

/* BPF-safe: fixed-bound loops, no libc. @comm is a NUL-terminated char[16]. */
static inline int is_infra_comm(const char *comm)
{
	int i, j;

	for (i = 0; i < PERCEPT_NR_INFRA; i++) {
		const char *want = percept_infra_comms[i];
		int match = 1;

		for (j = 0; j < PERCEPT_COMM_LEN - 1; j++) {
			if (comm[j] != want[j]) {
				match = 0;
				break;
			}
			if (comm[j] == '\0')
				break;
		}
		if (match)
			return 1;
	}
	return 0;
}

/* task_struct.flags bit: kernel thread (PF_KTHREAD in linux/sched.h). */
#define PERCEPT_PF_KTHREAD 0x00200000U

/*
 * Tasks that are PERCEPTIBLE regardless of class_map: kernel threads, the
 * scheduler daemon itself (@daemon_tgid, 0 = unset) and INFRA-listed comms.
 */
static inline int is_always_perceptible(unsigned int pflags, __u32 tgid,
					__u32 daemon_tgid, int infra)
{
	if (pflags & PERCEPT_PF_KTHREAD)
		return 1;
	if (daemon_tgid && tgid == daemon_tgid)
		return 1;
	return infra ? 1 : 0;
}

/* Effective class of a class_map entry: stale entries decay to BACKGROUND. */
static inline __u32 entry_class(const struct class_entry *e, __u64 now_ns, __u64 stale_ns)
{
	if (e->cls != CLASS_PERCEPTIBLE)
		return CLASS_BACKGROUND;
	if (now_ns - e->set_ns > stale_ns)
		return CLASS_BACKGROUND;
	return CLASS_PERCEPTIBLE;
}

#endif /* __SCX_PERCEPT_H */

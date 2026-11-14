/* SPDX-License-Identifier: GPL-2.0 */
/*
 * CPU-bound guard: a perceptible task that exhausts @threshold consecutive
 * slices is flagged cpu_bound (loses boost, strict queue and preemption; still
 * exempt from the background budget). A flagged task clears only after
 * @clear_threshold voluntary short slices (sleep, yield). Exhausted slices in
 * between do not reset that count, so a bursty interactive task (two full
 * slices then a sleep per frame) still clears, while a compiler that never
 * sleeps never does. Preempted short slices are neutral: they neither count
 * toward clearing nor reset the exhausted streak, so a preemption kick hands
 * nothing back to a compiler. The flag and the exhausted streak are copied to
 * children at fork (make -> cc1). Header-only, shared with unit tests.
 */
#ifndef __GUARD_H
#define __GUARD_H

#include "scx_percept.h"

struct guard_state {
	__u32 full_slices;	/* consecutive exhausted slices */
	__u32 short_slices;	/* voluntary short slices while flagged */
	__u8 cpu_bound;		/* the flag */
};

/*
 * A slice counts as exhausted when the task was on CPU for at least the slice
 * it was handed. The kernel also zeroes p->scx.slice on SCX_KICK_PREEMPT, so
 * the slice field alone cannot tell a preempted task from one that ran out.
 */
static inline int guard_slice_exhausted(__u64 ran_ns, __u64 slice_ns)
{
	return ran_ns >= slice_ns;
}

/*
 * Returns the new cpu_bound flag. @voluntary: the task left the CPU of its own
 * accord (ops.stopping with runnable == false); a preempted short slice has
 * voluntary == 0 and changes nothing.
 */
static inline int guard_update(struct guard_state *g, int slice_exhausted,
			       int voluntary, __u32 threshold, __u32 clear_threshold)
{
	if (slice_exhausted) {
		if (g->full_slices != 0xffffffffu)
			g->full_slices++;
		if (g->full_slices >= threshold)
			g->cpu_bound = 1;
		return g->cpu_bound;
	}
	if (!voluntary)
		return g->cpu_bound;
	g->full_slices = 0;
	if (!g->cpu_bound)
		return 0;
	if (g->short_slices != 0xffffffffu)
		g->short_slices++;
	if (g->short_slices >= clear_threshold) {
		g->cpu_bound = 0;
		g->short_slices = 0;
	}
	return g->cpu_bound;
}

/* Fork: the child starts where the parent is, minus the clearing streak. */
static inline void guard_inherit(struct guard_state *child, const struct guard_state *parent)
{
	child->full_slices = parent->full_slices;
	child->short_slices = 0;
	child->cpu_bound = parent->cpu_bound;
}

#endif /* __GUARD_H */

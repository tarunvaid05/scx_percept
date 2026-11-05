/* SPDX-License-Identifier: GPL-2.0 */
/*
 * CPU-bound guard: a perceptible task that exhausts @threshold consecutive
 * slices is flagged cpu_bound (loses boost, strict queue and preemption; still
 * exempt from the background budget). Any slice that ends early (sleep, yield)
 * clears the streak and the flag. Header-only, shared with unit tests.
 */
#ifndef __GUARD_H
#define __GUARD_H

#include "scx_percept.h"

/*
 * A slice counts as exhausted when the task was on CPU for at least the slice
 * it was handed. The kernel also zeroes p->scx.slice on SCX_KICK_PREEMPT, so
 * the slice field alone cannot tell a preempted task from one that ran out.
 */
static inline int guard_slice_exhausted(__u64 ran_ns, __u64 slice_ns)
{
	return ran_ns >= slice_ns;
}

/* Returns the new cpu_bound flag. */
static inline int guard_update(__u32 *full_slices, __u8 *cpu_bound,
			       int slice_exhausted, __u32 threshold)
{
	if (!slice_exhausted) {
		*full_slices = 0;
		*cpu_bound = 0;
		return 0;
	}
	if (*full_slices != 0xffffffffu)
		(*full_slices)++;
	if (*full_slices >= threshold)
		*cpu_bound = 1;
	return *cpu_bound;
}

#endif /* __GUARD_H */

/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Token bucket limiting BACKGROUND CPU time under PRESSURE. Header-only,
 * no libc: shared by the BPF scheduler and the userspace unit tests.
 */
#ifndef __BUDGET_H
#define __BUDGET_H

#include "scx_percept.h"

struct budget {
	__u64 tokens_ns;
	__u64 cap_ns;
	__u64 last_refill_ns;
};

/*
 * Add pct/100 * nr_cpus * (now - last_refill) tokens, capped at one window's
 * worth (pct/100 * nr_cpus * window_ns). A zero-initialised bucket therefore
 * fills to the cap on its first refill. A clock that did not advance adds
 * nothing and leaves last_refill untouched.
 */
static inline void budget_refill(struct budget *b, __u64 now_ns, __u32 pct,
				 __u32 nr_cpus, __u64 window_ns)
{
	__u64 elapsed, add;

	b->cap_ns = window_ns * nr_cpus * pct / 100;
	if (now_ns <= b->last_refill_ns)
		return;
	elapsed = now_ns - b->last_refill_ns;
	b->last_refill_ns = now_ns;
	add = elapsed * nr_cpus * pct / 100;
	b->tokens_ns += add;
	if (b->tokens_ns > b->cap_ns)
		b->tokens_ns = b->cap_ns;
}

/* Spend @ns tokens if available: returns 1 and subtracts, else 0 (unchanged). */
static inline int budget_take(struct budget *b, __u64 ns)
{
	if (b->tokens_ns < ns)
		return 0;
	b->tokens_ns -= ns;
	return 1;
}

/*
 * A dispatch paid @paid_ns up front (0 for a floor dispatch); the task then
 * ran @ran_ns. Return the unused part, never more than the cap. Overruns
 * (tick granularity, preemption lag) are not charged again.
 */
static inline void budget_settle(struct budget *b, __u64 paid_ns, __u64 ran_ns)
{
	if (ran_ns >= paid_ns)
		return;
	b->tokens_ns += paid_ns - ran_ns;
	if (b->tokens_ns > b->cap_ns)
		b->tokens_ns = b->cap_ns;
}

#endif /* __BUDGET_H */

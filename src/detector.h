/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Pressure detector: runqueue-wait histogram of PERCEPTIBLE tasks per window,
 * p95 estimate, and the NORMAL <-> PRESSURE state machine with asymmetric
 * hysteresis. Header-only, no libc, constant-bound loops: compiled into both
 * the BPF scheduler and the userspace unit tests.
 */
#ifndef __DETECTOR_H
#define __DETECTOR_H

#include "scx_percept.h"

#define DETECTOR_NR_BUCKETS 8

struct detector_state {
	__u32 hist[DETECTOR_NR_BUCKETS];
	__u32 state;		/* enum percept_state */
	__u32 hi_count;		/* consecutive windows with p95 > t_hi */
	__u32 lo_count;		/* consecutive windows with p95 < t_lo */
	__u64 last_window_ns;
	__u64 nr_transitions;
	__u64 last_p95_ns;	/* p95 of the most recent completed window */
};

/* Bucket lower bounds in ns: 0-100, 100-250, 250-500, 500-1000, 1000-2000,
 * 2000-4000, 4000-8000, 8000+ us. */
static const __u64 detector_bounds_ns[DETECTOR_NR_BUCKETS] = {
	0, 100000, 250000, 500000, 1000000, 2000000, 4000000, 8000000,
};

/* Record one wait sample (ns). */
static inline void detector_record(struct detector_state *d, __u64 wait_ns)
{
	int i, b = 0;

	for (i = 1; i < DETECTOR_NR_BUCKETS; i++)
		if (wait_ns >= detector_bounds_ns[i])
			b = i;
	/* Concurrent recorders on different CPUs: atomic add (M4). */
	__sync_fetch_and_add(&d->hist[b], 1);
}

/* Lower bound (ns) of the bucket where the cumulative count crosses 95 %; 0 if empty. */
static inline __u64 detector_p95_ns(const struct detector_state *d)
{
	__u64 total = 0, cum = 0;
	int i;

	for (i = 0; i < DETECTOR_NR_BUCKETS; i++)
		total += d->hist[i];
	if (!total)
		return 0;
	for (i = 0; i < DETECTOR_NR_BUCKETS; i++) {
		cum += d->hist[i];
		if (cum * 100 >= total * 95)
			return detector_bounds_ns[i];
	}
	return detector_bounds_ns[DETECTOR_NR_BUCKETS - 1];
}

/*
 * Close the window. Enter PRESSURE after n_hi consecutive windows with
 * p95 >= t_hi (p95 is a bucket lower bound, so every sample in that bucket
 * is at least t_hi); leave after n_lo consecutive windows with p95 < t_lo. A window
 * that breaks a streak resets it. An empty window counts as p95 == 0, so a
 * dead daemon (no perceptible tasks, no samples) decays to NORMAL.
 */
static inline __u32 detector_tick(struct detector_state *d, const struct percept_cfg *c)
{
	__u64 p95 = detector_p95_ns(d);
	int i;

	d->last_p95_ns = p95;
	if (d->state == STATE_NORMAL) {
		if (p95 >= c->t_hi_ns)
			d->hi_count++;
		else
			d->hi_count = 0;
		if (d->hi_count >= c->n_hi) {
			d->state = STATE_PRESSURE;
			d->nr_transitions++;
			d->hi_count = 0;
			d->lo_count = 0;
		}
	} else {
		if (p95 < c->t_lo_ns)
			d->lo_count++;
		else
			d->lo_count = 0;
		if (d->lo_count >= c->n_lo) {
			d->state = STATE_NORMAL;
			d->nr_transitions++;
			d->hi_count = 0;
			d->lo_count = 0;
		}
	}
	for (i = 0; i < DETECTOR_NR_BUCKETS; i++)
		d->hist[i] = 0;
	return d->state;
}

#endif /* __DETECTOR_H */

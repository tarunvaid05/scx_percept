/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Transition log: a fixed ring of (timestamp, state) written by the BPF window
 * timer on every NORMAL/PRESSURE change and drained by the loader, which prints
 * one "transition t_ms=... state=..." line per entry for the state timeline
 * plot. Single writer (the timer), single reader (the loader); head only
 * grows, so the reader can tell how many entries it missed. Header-only,
 * shared with unit tests.
 */
#ifndef __TRANSLOG_H
#define __TRANSLOG_H

#include "scx_percept.h"

#define TRANSLOG_SIZE 256

struct translog_entry {
	__u64 ts_ns;
	__u32 state;
	__u32 pad;
};

struct translog {
	struct translog_entry e[TRANSLOG_SIZE];
	__u64 head;		/* total entries ever written */
};

static inline void translog_push(struct translog *l, __u64 ts_ns, __u32 state)
{
	struct translog_entry *ent = &l->e[l->head % TRANSLOG_SIZE];

	ent->ts_ns = ts_ns;
	ent->state = state;
	l->head++;
}

/*
 * Copy entries [*seen, head) oldest first into @out (at most @max), advance
 * *seen. Entries overwritten before being read are counted in *lost (set,
 * not accumulated) and skipped. Returns the number copied.
 */
static inline int translog_drain(const struct translog *l, __u64 *seen,
				 struct translog_entry *out, int max, __u64 *lost)
{
	__u64 head = l->head;
	int n = 0;

	*lost = 0;
	if (head - *seen > TRANSLOG_SIZE) {
		*lost = head - *seen - TRANSLOG_SIZE;
		*seen = head - TRANSLOG_SIZE;
	}
	while (*seen < head && n < max) {
		out[n++] = l->e[*seen % TRANSLOG_SIZE];
		(*seen)++;
	}
	return n;
}

#endif /* __TRANSLOG_H */

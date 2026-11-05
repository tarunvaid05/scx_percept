/* SPDX-License-Identifier: GPL-2.0 */
#include <string.h>
#include "pidset.h"

void pidset_clear(struct pidset *s)
{
	s->n = 0;
}

static int lower_bound(const struct pidset *s, pid_t pid)
{
	int lo = 0, hi = s->n;

	while (lo < hi) {
		int mid = (lo + hi) / 2;

		if (s->pids[mid] < pid)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

int pidset_has(const struct pidset *s, pid_t pid)
{
	int i = lower_bound(s, pid);

	return i < s->n && s->pids[i] == pid;
}

int pidset_add(struct pidset *s, pid_t pid)
{
	int i = lower_bound(s, pid);

	if (i < s->n && s->pids[i] == pid)
		return 0;
	if (s->n >= PIDSET_MAX)
		return 0;
	memmove(&s->pids[i + 1], &s->pids[i], (s->n - i) * sizeof(pid_t));
	s->pids[i] = pid;
	s->n++;
	return 1;
}

void pidset_diff(const struct pidset *prev, const struct pidset *cur,
		 struct pidset *added, struct pidset *removed)
{
	int i;

	if (added) {
		pidset_clear(added);
		for (i = 0; i < cur->n; i++)
			if (!pidset_has(prev, cur->pids[i]))
				pidset_add(added, cur->pids[i]);
	}
	if (removed) {
		pidset_clear(removed);
		for (i = 0; i < prev->n; i++)
			if (!pidset_has(cur, prev->pids[i]))
				pidset_add(removed, prev->pids[i]);
	}
}

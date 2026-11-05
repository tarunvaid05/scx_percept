/* SPDX-License-Identifier: GPL-2.0 */
/* Small sorted, duplicate-free PID set used to diff perceptible sets. */
#ifndef __PIDSET_H
#define __PIDSET_H

#include <sys/types.h>

#define PIDSET_MAX 4096

struct pidset {
	int n;
	pid_t pids[PIDSET_MAX];
};

void pidset_clear(struct pidset *s);
/* Insert @pid keeping order; no-op if present or full. Returns 1 if inserted. */
int pidset_add(struct pidset *s, pid_t pid);
int pidset_has(const struct pidset *s, pid_t pid);
/*
 * Members of @cur not in @prev go to @added, members of @prev not in @cur go
 * to @removed. Either output may be NULL.
 */
void pidset_diff(const struct pidset *prev, const struct pidset *cur,
		 struct pidset *added, struct pidset *removed);

#endif

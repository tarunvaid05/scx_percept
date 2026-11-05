/* SPDX-License-Identifier: GPL-2.0 */
/* /proc walker: process trees and comm lookup. */
#ifndef __PROCTREE_H
#define __PROCTREE_H

#include <sys/types.h>

/*
 * Fill @out with @root and every descendant process (by ppid), up to @max.
 * Returns the count; 0 if @root does not exist. One pass over /proc.
 * Entries that vanish mid-walk are skipped.
 */
int proctree_descendants(pid_t root, pid_t *out, int max);

/* comm of @pid into @out (16 bytes, NUL-terminated). 0 on success, -1 if gone. */
int proctree_comm(pid_t pid, char out[16]);

#endif

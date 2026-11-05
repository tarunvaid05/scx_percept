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

/*
 * Climb the ppid chain from @pid until @is_boundary(ppid, parent comm) says
 * the parent is a launcher (shell, session manager, pid 1), or the parent is
 * gone. Returns the highest ancestor below the boundary; @pid itself if its
 * parent is already a boundary or unreadable.
 */
pid_t proctree_climb(pid_t pid, int (*is_boundary)(pid_t ppid, const char *pcomm));

/* Launcher comms that end a climb: init/systemd, gnome-shell, terminals, shells. */
int proctree_is_launcher_comm(const char *comm);

/* proctree_climb with the default launcher boundary. */
pid_t proctree_app_root(pid_t pid);

/* comm of @pid into @out (16 bytes, NUL-terminated). 0 on success, -1 if gone. */
int proctree_comm(pid_t pid, char out[16]);

#endif

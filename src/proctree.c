/* SPDX-License-Identifier: GPL-2.0 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include "proctree.h"

struct proc_rec {
	pid_t pid;
	pid_t ppid;
};

/* ppid of @pid from /proc/<pid>/stat; -1 if the entry vanished. */
static pid_t read_ppid(pid_t pid)
{
	char path[64], buf[512];
	FILE *f;
	char *close;
	long ppid;

	snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
	f = fopen(path, "r");
	if (!f)
		return -1;
	if (!fgets(buf, sizeof(buf), f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	/* "pid (comm) state ppid ..." — comm may contain spaces and parens */
	close = strrchr(buf, ')');
	if (!close || sscanf(close + 1, " %*c %ld", &ppid) != 1)
		return -1;
	return (pid_t)ppid;
}

/* One pass over /proc. Returns count, fills malloc'd *recs (caller frees). */
static int snapshot(struct proc_rec **recs)
{
	DIR *d = opendir("/proc");
	struct dirent *de;
	int n = 0, cap = 1024;

	*recs = NULL;
	if (!d)
		return 0;
	*recs = malloc(cap * sizeof(**recs));
	if (!*recs) {
		closedir(d);
		return 0;
	}
	while ((de = readdir(d))) {
		pid_t pid, ppid;

		if (!isdigit((unsigned char)de->d_name[0]))
			continue;
		pid = (pid_t)atol(de->d_name);
		ppid = read_ppid(pid);
		if (ppid < 0)
			continue;	/* vanished mid-walk */
		if (n == cap) {
			struct proc_rec *grown = realloc(*recs, cap * 2 * sizeof(**recs));

			if (!grown)
				break;
			*recs = grown;
			cap *= 2;
		}
		(*recs)[n].pid = pid;
		(*recs)[n].ppid = ppid;
		n++;
	}
	closedir(d);
	return n;
}

int proctree_descendants(pid_t root, pid_t *out, int max)
{
	struct proc_rec *recs;
	char *in_tree;
	int n, i, count = 0, grew, root_seen = 0;

	if (root <= 0 || max <= 0)
		return 0;
	n = snapshot(&recs);
	if (n == 0) {
		free(recs);
		return 0;
	}
	in_tree = calloc(n, 1);
	if (!in_tree) {
		free(recs);
		return 0;
	}
	for (i = 0; i < n; i++)
		if (recs[i].pid == root) {
			in_tree[i] = 1;
			root_seen = 1;
		}
	if (!root_seen)
		goto out;

	/* Propagate membership down the ppid chain until a pass adds nothing. */
	do {
		grew = 0;
		for (i = 0; i < n; i++) {
			int j;

			if (in_tree[i] || recs[i].ppid <= 0)
				continue;
			for (j = 0; j < n; j++)
				if (recs[j].pid == recs[i].ppid && in_tree[j]) {
					in_tree[i] = 1;
					grew = 1;
					break;
				}
		}
	} while (grew);

	for (i = 0; i < n && count < max; i++)
		if (in_tree[i])
			out[count++] = recs[i].pid;
out:
	free(in_tree);
	free(recs);
	return count;
}

static const char *const launcher_comms[] = {
	"systemd", "init", "gnome-shell", "gnome-terminal-", "kgx", "tmux: server",
	"bash", "zsh", "fish", "sh", "dash", "ksh", NULL,
};

int proctree_is_launcher_comm(const char *comm)
{
	for (int i = 0; launcher_comms[i]; i++)
		if (strcmp(comm, launcher_comms[i]) == 0)
			return 1;
	return 0;
}

pid_t proctree_climb(pid_t pid, int (*is_boundary)(pid_t ppid, const char *pcomm))
{
	for (int depth = 0; depth < 64; depth++) {
		pid_t ppid = read_ppid(pid);
		char pcomm[16];

		if (ppid <= 1 || ppid == pid)
			return pid;
		if (proctree_comm(ppid, pcomm) < 0)
			return pid;
		if (is_boundary(ppid, pcomm))
			return pid;
		pid = ppid;
	}
	return pid;
}

static int default_boundary(pid_t ppid, const char *pcomm)
{
	return ppid == 1 || proctree_is_launcher_comm(pcomm);
}

pid_t proctree_app_root(pid_t pid)
{
	return proctree_climb(pid, default_boundary);
}

int proctree_comm(pid_t pid, char out[16])
{
	char path[64];
	FILE *f;
	size_t len;

	snprintf(path, sizeof(path), "/proc/%d/comm", (int)pid);
	f = fopen(path, "r");
	if (!f)
		return -1;
	if (!fgets(out, 16, f)) {
		fclose(f);
		return -1;
	}
	fclose(f);
	len = strlen(out);
	if (len && out[len - 1] == '\n')
		out[len - 1] = '\0';
	return 0;
}

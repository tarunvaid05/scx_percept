/* SPDX-License-Identifier: GPL-2.0 */
/*
 * scx_percept userspace loader.
 *
 * Task 1: open/load/attach the BPF scheduler, print stats once a second,
 * detach on SIGINT/SIGTERM. Signal polling (focus, audio) comes in Task 4.
 */
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <getopt.h>
#include <libgen.h>
#include <bpf/bpf.h>
#include <scx/common.h>
#include "scx_percept.h"
#include "classmap.h"
#include "scx_percept.skel.h"

static const char help_fmt[] =
"scx_percept: perceptibility-aware sched_ext scheduler.\n"
"\n"
"Usage: %s [--verbose] [--mark-pid PID]\n"
"\n"
"  -m, --mark-pid PID   Mark process PID as PERCEPTIBLE (refreshed every second)\n"
"  -v, --verbose        Print libbpf debug messages\n"
"  -h, --help           Display this help and exit\n";

static bool verbose;
static __u32 mark_pid;
static volatile int exit_req;

static int libbpf_print_fn(enum libbpf_print_level level, const char *format, va_list args)
{
	if (level == LIBBPF_DEBUG && !verbose)
		return 0;
	return vfprintf(stderr, format, args);
}

static void sigint_handler(int sig)
{
	exit_req = 1;
}

static void print_stats(struct scx_percept *skel)
{
	const struct percept_stats *st = &skel->bss->stats;

	printf("state=%s enq_percept=%llu enq_bg=%llu transitions=%llu guard_flagged=%llu budget_deferred=%llu\n",
	       st->state == STATE_PRESSURE ? "PRESSURE" : "NORMAL",
	       (unsigned long long)st->nr_enq_percept,
	       (unsigned long long)st->nr_enq_bg,
	       (unsigned long long)st->nr_transitions,
	       (unsigned long long)st->nr_guard_flagged,
	       (unsigned long long)st->nr_budget_deferred);
	fflush(stdout);
}

int main(int argc, char **argv)
{
	static const struct option long_opts[] = {
		{ "verbose", no_argument, NULL, 'v' },
		{ "mark-pid", required_argument, NULL, 'm' },
		{ "help", no_argument, NULL, 'h' },
		{ NULL, 0, NULL, 0 },
	};
	struct scx_percept *skel;
	struct bpf_link *link;
	__u64 ecode;
	int opt, map_fd;

	libbpf_set_print(libbpf_print_fn);
	signal(SIGINT, sigint_handler);
	signal(SIGTERM, sigint_handler);

restart:
	optind = 1;
	skel = SCX_OPS_OPEN(percept_ops, scx_percept);

	while ((opt = getopt_long(argc, argv, "vm:h", long_opts, NULL)) != -1) {
		switch (opt) {
		case 'v':
			verbose = true;
			break;
		case 'm':
			mark_pid = strtoul(optarg, NULL, 10);
			break;
		default:
			fprintf(stderr, help_fmt, basename(argv[0]));
			scx_percept__destroy(skel);
			return opt != 'h';
		}
	}

	SCX_OPS_LOAD(skel, percept_ops, scx_percept, uei);
	link = SCX_OPS_ATTACH(skel, percept_ops, scx_percept);
	map_fd = bpf_map__fd(skel->maps.class_map);

	while (!exit_req && !UEI_EXITED(skel, uei)) {
		if (mark_pid &&
		    classmap_set(map_fd, mark_pid, CLASS_PERCEPTIBLE, monotonic_now_ns()))
			fprintf(stderr, "classmap_set(%u) failed: %s\n", mark_pid, strerror(errno));
		print_stats(skel);
		sleep(1);
	}

	bpf_link__destroy(link);
	ecode = UEI_REPORT(skel, uei);
	scx_percept__destroy(skel);

	if (UEI_ECODE_RESTART(ecode))
		goto restart;
	return 0;
}

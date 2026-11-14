/* SPDX-License-Identifier: GPL-2.0 */
/*
 * scx_percept userspace loader.
 *
 * Open/load/attach the BPF scheduler, poll perception signals (focused window
 * every 100 ms, audio streams every 500 ms), expand them to process trees and
 * keep class_map in sync. Prints stats once a second; detaches on SIGINT.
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
#include "detector.h"
#include "pidset.h"
#include "proctree.h"
#include "signals.h"
#include "translog.h"
#include "scx_percept.skel.h"

static const char help_fmt[] =
"scx_percept: perceptibility-aware sched_ext scheduler.\n"
"\n"
"Usage: %s [--verbose] [--mark-pid PID] [--dry-run] [--trace] [--no-focus]\n"
"\n"
"  -n, --dry-run        Poll signals and print the perceptible set; do not load BPF\n"
"  -t, --trace          bpf_printk every enqueue (read /sys/kernel/tracing/trace_pipe)\n"
"  -m, --mark-pid PID   Mark process PID as PERCEPTIBLE (refreshed every second)\n"
"      --no-focus       Ignore the focused window (eval: the terminal running the\n"
"                       workload would otherwise be perceptible)\n"
"  -v, --verbose        Print libbpf debug messages\n"
"  -h, --help           Display this help and exit\n"
"\n"
"Tuning (defaults from the design spec):\n"
"      --t-hi-us US       p95 wait that counts as pressure (2000)\n"
"      --t-lo-us US       p95 wait that counts as calm (500)\n"
"      --n-hi N           windows above t-hi before PRESSURE (3)\n"
"      --n-lo N           windows below t-lo before NORMAL (20)\n"
"      --window-us US     detector window (10000)\n"
"      --budget-pct PCT   background CPU share under PRESSURE (25)\n"
"      --floor-ms MS      background progress floor (50)\n"
"      --guard-slices N   exhausted slices before CPU-bound flag (8)\n"
"      --guard-clear-slices N  short slices before the CPU-bound flag clears (4)\n"
"      --weight-boost X   perceptible weight multiplier (4)\n"
"      --slice-percept-us US / --slice-bg-us US / --slice-bg-pressure-us US\n"
"      --no-infra-list    ablation: ignore the static INFRA comm list\n";

enum {
	OPT_T_HI = 256, OPT_T_LO, OPT_N_HI, OPT_N_LO, OPT_WINDOW, OPT_BUDGET,
	OPT_FLOOR, OPT_GUARD, OPT_GUARD_CLEAR, OPT_BOOST, OPT_SL_P, OPT_SL_BG, OPT_SL_BGP, OPT_NO_INFRA,
	OPT_NO_FOCUS,
};

static bool verbose;
static __u32 mark_pid;
static bool dry_run;
static bool no_focus;

/*
 * Poll periods are measured in elapsed time, not loop iterations: a slow
 * gdbus/pw-dump (up to 2 s each) must not delay the stamp refresh past
 * cfg.stale_ns, or every perceptible process decays to BACKGROUND.
 */
#define TICK_US		100000		/* 100 ms: focus poll */
#define AUDIO_NS	500000000ULL	/* 500 ms */
#define REFRESH_NS	1000000000ULL	/* 1 s: stamp refresh + stats */
#define MAX_AUDIO	64
static volatile int exit_req;
static unsigned long classmap_errors;	/* failed class_map updates (map full, ...) */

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

static void print_stats(struct scx_percept *skel);

/* Print every state change since the last call, as ms since the scheduler attached. */
static void print_transitions(struct scx_percept *skel, __u64 *seen, __u64 start_ns)
{
	struct translog_entry ent[TRANSLOG_SIZE];
	__u64 lost;
	int n = translog_drain(&skel->bss->translog, seen, ent, TRANSLOG_SIZE, &lost);

	if (lost)
		printf("transition lost=%llu\n", (unsigned long long)lost);
	for (int i = 0; i < n; i++)
		printf("transition t_ms=%.1f state=%s\n",
		       (double)(ent[i].ts_ns - start_ns) / 1e6,
		       ent[i].state == STATE_PRESSURE ? "PRESSURE" : "NORMAL");
	if (n || lost)
		fflush(stdout);
}

struct poller {
	struct pidset cur, prev;
	pid_t focus;
	pid_t audio[MAX_AUDIO];
	int n_audio;
	__u64 last_audio_ns, last_refresh_ns;
};

static void add_tree(struct pidset *set, pid_t root)
{
	static pid_t tmp[PIDSET_MAX];
	int n = proctree_descendants(root, tmp, PIDSET_MAX);

	for (int i = 0; i < n; i++)
		pidset_add(set, tmp[i]);
}

/* Rebuild the perceptible set from the latest signals. */
static void poller_build(struct poller *P)
{
	pidset_clear(&P->cur);
	if (P->focus > 0)
		add_tree(&P->cur, P->focus);
	/*
	 * Audio stream PIDs are leaves (Chrome's AudioService is a sibling of
	 * the renderer that plays): climb to the application root first.
	 */
	for (int i = 0; i < P->n_audio; i++)
		add_tree(&P->cur, proctree_app_root(P->audio[i]));
	if (mark_pid)
		add_tree(&P->cur, (pid_t)mark_pid);
}

/* Push set changes into class_map; refresh every stamp when @refresh. */
static void poller_apply(struct poller *P, int map_fd, bool refresh)
{
	struct pidset added, removed;
	__u64 now = monotonic_now_ns();

	pidset_diff(&P->prev, &P->cur, &added, &removed);
	for (int i = 0; i < removed.n; i++)
		classmap_clear(map_fd, removed.pids[i]);
	if (refresh) {
		for (int i = 0; i < P->cur.n; i++)
			if (classmap_set(map_fd, P->cur.pids[i], CLASS_PERCEPTIBLE, now))
				classmap_errors++;
	} else {
		for (int i = 0; i < added.n; i++)
			if (classmap_set(map_fd, added.pids[i], CLASS_PERCEPTIBLE, now))
				classmap_errors++;
	}
	P->prev = P->cur;
}

static void print_set(const struct poller *P)
{
	printf("focus=%d audio=%d perceptible=%d:", (int)P->focus, P->n_audio, P->cur.n);
	for (int i = 0; i < P->cur.n && i < 32; i++) {
		char comm[16] = "?";

		proctree_comm(P->cur.pids[i], comm);
		printf(" %d(%s)", (int)P->cur.pids[i], comm);
	}
	if (P->cur.n > 32)
		printf(" ...");
	printf("\n");
	fflush(stdout);
}

/* One scheduler session: returns the UEI exit code. Signal polling happens here. */
static __u64 run(struct scx_percept *skel, struct bpf_link **link)
{
	struct poller P = { .focus = -1 };
	int map_fd = -1;
	__u64 start_ns = monotonic_now_ns(), trans_seen = 0;

	if (!dry_run) {
		*link = SCX_OPS_ATTACH(skel, percept_ops, scx_percept);
		map_fd = bpf_map__fd(skel->maps.class_map);
	}

	while (!exit_req && (dry_run || !UEI_EXITED(skel, uei))) {
		__u64 now = monotonic_now_ns();
		bool refresh = now - P.last_refresh_ns >= REFRESH_NS;

		if (refresh)
			P.last_refresh_ns = now;
		P.focus = no_focus ? -1 : focus_poll();
		if (now - P.last_audio_ns >= AUDIO_NS) {
			P.last_audio_ns = now;
			P.n_audio = audio_poll(P.audio, MAX_AUDIO);
		}
		poller_build(&P);
		if (dry_run) {
			if (refresh)
				print_set(&P);
		} else {
			poller_apply(&P, map_fd, refresh);
			print_transitions(skel, &trans_seen, start_ns);
			if (refresh)
				print_stats(skel);
		}
		usleep(TICK_US);
	}
	if (dry_run)
		return 0;
	bpf_link__destroy(*link);
	return UEI_REPORT(skel, uei);
}

static void print_stats(struct scx_percept *skel)
{
	const struct percept_stats *st = &skel->bss->stats;
	const struct detector_state *det = &skel->bss->det;

	printf("state=%s p95_us=%llu enq_percept=%llu enq_bg=%llu transitions=%llu guard_flagged=%llu budget_deferred=%llu classmap_err=%lu\n",
	       st->state == STATE_PRESSURE ? "PRESSURE" : "NORMAL",
	       (unsigned long long)det->last_p95_ns / 1000,
	       (unsigned long long)st->nr_enq_percept,
	       (unsigned long long)st->nr_enq_bg,
	       (unsigned long long)st->nr_transitions,
	       (unsigned long long)st->nr_guard_flagged,
	       (unsigned long long)st->nr_budget_deferred, classmap_errors);
	fflush(stdout);
}

int main(int argc, char **argv)
{
	static const struct option long_opts[] = {
		{ "verbose", no_argument, NULL, 'v' },
		{ "mark-pid", required_argument, NULL, 'm' },
		{ "dry-run", no_argument, NULL, 'n' },
		{ "trace", no_argument, NULL, 't' },
		{ "t-hi-us", required_argument, NULL, OPT_T_HI },
		{ "t-lo-us", required_argument, NULL, OPT_T_LO },
		{ "n-hi", required_argument, NULL, OPT_N_HI },
		{ "n-lo", required_argument, NULL, OPT_N_LO },
		{ "window-us", required_argument, NULL, OPT_WINDOW },
		{ "budget-pct", required_argument, NULL, OPT_BUDGET },
		{ "floor-ms", required_argument, NULL, OPT_FLOOR },
		{ "guard-slices", required_argument, NULL, OPT_GUARD },
		{ "guard-clear-slices", required_argument, NULL, OPT_GUARD_CLEAR },
		{ "weight-boost", required_argument, NULL, OPT_BOOST },
		{ "slice-percept-us", required_argument, NULL, OPT_SL_P },
		{ "slice-bg-us", required_argument, NULL, OPT_SL_BG },
		{ "slice-bg-pressure-us", required_argument, NULL, OPT_SL_BGP },
		{ "no-infra-list", no_argument, NULL, OPT_NO_INFRA },
		{ "no-focus", no_argument, NULL, OPT_NO_FOCUS },
		{ "help", no_argument, NULL, 'h' },
		{ NULL, 0, NULL, 0 },
	};
	struct scx_percept *skel;
	struct bpf_link *link;
	struct percept_cfg *c;
	__u64 ecode;
	int opt, exit_kind;

	libbpf_set_print(libbpf_print_fn);
	signal(SIGINT, sigint_handler);
	signal(SIGTERM, sigint_handler);

restart:
	optind = 1;
	skel = SCX_OPS_OPEN(percept_ops, scx_percept);
	c = &skel->data->cfg;

	while ((opt = getopt_long(argc, argv, "vm:nth", long_opts, NULL)) != -1) {
		switch (opt) {
		case 'v':
			verbose = true;
			break;
		case 'm':
			mark_pid = strtoul(optarg, NULL, 10);
			break;
		case 'n':
			dry_run = true;
			break;
		case 't':
			skel->rodata->trace_enqueue = true;
			break;
		case OPT_T_HI:	c->t_hi_ns = strtoull(optarg, NULL, 10) * 1000; break;
		case OPT_T_LO:	c->t_lo_ns = strtoull(optarg, NULL, 10) * 1000; break;
		case OPT_N_HI:	c->n_hi = strtoul(optarg, NULL, 10); break;
		case OPT_N_LO:	c->n_lo = strtoul(optarg, NULL, 10); break;
		case OPT_WINDOW: c->window_ns = strtoull(optarg, NULL, 10) * 1000; break;
		case OPT_BUDGET: c->budget_pct = strtoul(optarg, NULL, 10); break;
		case OPT_FLOOR:	c->floor_ns = strtoull(optarg, NULL, 10) * 1000000; break;
		case OPT_GUARD:	c->guard_slices = strtoul(optarg, NULL, 10); break;
		case OPT_GUARD_CLEAR: c->guard_clear_slices = strtoul(optarg, NULL, 10); break;
		case OPT_BOOST:	c->weight_boost = strtoul(optarg, NULL, 10); break;
		case OPT_SL_P:	c->slice_percept_ns = strtoull(optarg, NULL, 10) * 1000; break;
		case OPT_SL_BG:	c->slice_bg_ns = strtoull(optarg, NULL, 10) * 1000; break;
		case OPT_SL_BGP: c->slice_bg_pressure_ns = strtoull(optarg, NULL, 10) * 1000; break;
		case OPT_NO_INFRA: skel->rodata->no_infra_list = true; break;
		case OPT_NO_FOCUS: no_focus = true; break;
		default:
			fprintf(stderr, help_fmt, basename(argv[0]));
			scx_percept__destroy(skel);
			return opt != 'h';
		}
	}

	if (!c->n_hi || !c->n_lo || !c->window_ns || !c->weight_boost || c->budget_pct > 100 ||
	    !c->guard_slices || !c->guard_clear_slices ||
	    !c->slice_percept_ns || !c->slice_bg_ns || !c->slice_bg_pressure_ns) {
		fprintf(stderr, "invalid tuning value (zero or budget > 100)\n");
		scx_percept__destroy(skel);
		return 1;
	}
	if (verbose)
		fprintf(stderr, "cfg: t_hi=%lluus t_lo=%lluus n_hi=%u n_lo=%u window=%lluus budget=%u%% floor=%llums guard=%u guard_clear=%u boost=%u\n",
			(unsigned long long)c->t_hi_ns / 1000, (unsigned long long)c->t_lo_ns / 1000,
			c->n_hi, c->n_lo, (unsigned long long)c->window_ns / 1000, c->budget_pct,
			(unsigned long long)c->floor_ns / 1000000, c->guard_slices, c->guard_clear_slices,
			c->weight_boost);
	skel->rodata->daemon_tgid = getpid();
	if (!dry_run)
		SCX_OPS_LOAD(skel, percept_ops, scx_percept, uei);
	ecode = run(skel, &link);
	exit_kind = skel->data->uei.kind;
	scx_percept__destroy(skel);

	if (UEI_ECODE_RESTART(ecode))
		goto restart;
	/* SCX_EXIT_ERROR and above: the kernel aborted the scheduler (scx_error, stall, ...). */
	return exit_kind >= 1024 ? 1 : 0;
}

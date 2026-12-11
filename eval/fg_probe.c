/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Foreground latency probe: sleep 1 ms, then do ~100 us of work, forever.
 * Models an interactive task (periodic short bursts). Prints iterations to
 * stderr on SIGTERM/SIGINT so a harness can record its progress.
 *
 * It also measures itself, independently of any tracer:
 *   late    = time the burst started - time the sleep should have ended
 *             (timer + wakeup + runqueue delay, as the task sees it)
 *   stretch = wall time of the burst - requested work
 *             (time lost to preemption while it was running)
 * and prints their percentiles (us) on a second stderr line:
 * SIGUSR1 discards the samples so far and SIGUSR2 stops recording, so a
 * harness can restrict both to its measurement window.
 *   fg_probe late_us p50=.. p95=.. p99=.. max=.. stretch_us p50=.. p95=.. p99=.. max=..
 */
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <string.h>

#define MAX_SAMPLES (1UL << 21)	/* 2M iterations: over 30 min at 1 kHz */

static volatile sig_atomic_t stop;
static unsigned long iters;

static void on_sig(int s) { (void)s; stop = 1; }
/* SIGUSR1: start a fresh measurement window; SIGUSR2: stop recording. */
static volatile sig_atomic_t rec = 1, reset;
static void on_usr(int s) { if (s == SIGUSR1) { reset = 1; rec = 1; } else { rec = 0; } }

static long now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000000L + ts.tv_nsec;
}

static int cmp_long(const void *a, const void *b)
{
	long x = *(const long *)a, y = *(const long *)b;
	return (x > y) - (x < y);
}
static double pct_us(long *v, unsigned long n, double q)
{
	return n ? v[(unsigned long)((n - 1) * q)] / 1000.0 : 0.0;
}
int main(int argc, char **argv)
{
	long work_ns = argc > 1 ? atol(argv[1]) * 1000L : 100000L;	/* us */
	long sleep_ns = argc > 2 ? atol(argv[2]) * 1000L : 1000000L;	/* us */
	struct timespec ts = { .tv_sec = sleep_ns / 1000000000L, .tv_nsec = sleep_ns % 1000000000L };
	volatile unsigned long sink = 0;
	long *late = malloc(MAX_SAMPLES * sizeof(long));
	long *stretch = malloc(MAX_SAMPLES * sizeof(long));
	unsigned long ns = 0;
	if (!late || !stretch)
		return 1;
	/* prefault so recording never takes a page fault inside the loop */
	memset(late, 0, MAX_SAMPLES * sizeof(long));
	memset(stretch, 0, MAX_SAMPLES * sizeof(long));

	signal(SIGTERM, on_sig);
	signal(SIGINT, on_sig);
	signal(SIGUSR1, on_usr);
	signal(SIGUSR2, on_usr);
	while (!stop) {
		long t0, t1, due = now_ns() + sleep_ns;

		nanosleep(&ts, NULL);
		t0 = now_ns();
		while ((t1 = now_ns()) - t0 < work_ns)
			sink++;
		iters++;
		if (reset) {
			reset = 0;
			ns = 0;
			continue;	/* this burst straddles the window start */
		}
		if (rec && ns < MAX_SAMPLES && !stop) {
			late[ns] = t0 - due;
			stretch[ns] = t1 - t0 - work_ns;
			ns++;
		}
	}
	fprintf(stderr, "fg_probe iters=%lu\n", iters);
	qsort(late, ns, sizeof(long), cmp_long);
	qsort(stretch, ns, sizeof(long), cmp_long);
	fprintf(stderr, "fg_probe late_us p50=%.1f p95=%.1f p99=%.1f max=%.1f stretch_us p50=%.1f p95=%.1f p99=%.1f max=%.1f\n",
		pct_us(late, ns, 0.50), pct_us(late, ns, 0.95), pct_us(late, ns, 0.99), pct_us(late, ns, 1.0),
		pct_us(stretch, ns, 0.50), pct_us(stretch, ns, 0.95), pct_us(stretch, ns, 0.99), pct_us(stretch, ns, 1.0));
	return 0;
}

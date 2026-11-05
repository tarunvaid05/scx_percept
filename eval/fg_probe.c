/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Foreground latency probe: sleep 1 ms, then do ~100 us of work, forever.
 * Models an interactive task (periodic short bursts). Prints iterations to
 * stderr on SIGTERM/SIGINT so a harness can record its progress.
 */
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stop;
static unsigned long iters;

static void on_sig(int s) { (void)s; stop = 1; }

static long now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000000L + ts.tv_nsec;
}

int main(int argc, char **argv)
{
	long work_ns = argc > 1 ? atol(argv[1]) * 1000L : 100000L;	/* us */
	long sleep_ns = argc > 2 ? atol(argv[2]) * 1000L : 1000000L;	/* us */
	struct timespec ts = { .tv_sec = sleep_ns / 1000000000L, .tv_nsec = sleep_ns % 1000000000L };
	volatile unsigned long sink = 0;

	signal(SIGTERM, on_sig);
	signal(SIGINT, on_sig);
	while (!stop) {
		long t0;

		nanosleep(&ts, NULL);
		t0 = now_ns();
		while (now_ns() - t0 < work_ns)
			sink++;
		iters++;
	}
	fprintf(stderr, "fg_probe iters=%lu\n", iters);
	return 0;
}

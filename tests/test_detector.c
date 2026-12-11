#include <stdio.h>
#include <string.h>
#include "detector.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define US(x) ((__u64)(x) * 1000ULL)

static const struct percept_cfg cfg = PERCEPT_CFG_DEFAULTS;

static void fill(struct detector_state *d, int n, __u64 wait_ns)
{
	for (int i = 0; i < n; i++)
		detector_record(d, wait_ns);
}

static void test_p95_empty(void)
{
	struct detector_state d = {0};

	CHECK(detector_p95_ns(&d) == 0);
}

static void test_p95_all_low(void)
{
	struct detector_state d = {0};

	fill(&d, 100, US(50));
	CHECK(detector_p95_ns(&d) == 0);	/* bucket 0-100 us: lower bound 0 */
}

static void test_p95_bucket_lower_bound(void)
{
	struct detector_state d = {0};

	fill(&d, 100, US(3000));
	CHECK(detector_p95_ns(&d) == US(2000));	/* 2000-4000 us bucket */
	memset(&d, 0, sizeof(d));
	fill(&d, 96, US(50));
	fill(&d, 4, US(3000));			/* 96 % low: p95 stays in low bucket */
	CHECK(detector_p95_ns(&d) == 0);
	memset(&d, 0, sizeof(d));
	fill(&d, 94, US(50));
	fill(&d, 6, US(3000));			/* 6 % high: p95 in the high bucket */
	CHECK(detector_p95_ns(&d) == US(2000));
	memset(&d, 0, sizeof(d));
	fill(&d, 10, US(100000));		/* 8000+ bucket */
	CHECK(detector_p95_ns(&d) == US(8000));
}

static void test_enter_after_n_hi(void)
{
	struct detector_state d = {0};

	for (int w = 1; w <= 3; w++) {
		fill(&d, 100, US(3000));
		__u32 st = detector_tick(&d, &cfg);
		if (w < 3)
			CHECK(st == STATE_NORMAL);
		else
			CHECK(st == STATE_PRESSURE);
	}
	CHECK(d.nr_transitions == 1);
	CHECK(d.hist[5] == 0);			/* histogram cleared by tick */
}

static void test_hi_streak_resets(void)
{
	struct detector_state d = {0};

	fill(&d, 100, US(3000)); detector_tick(&d, &cfg);
	fill(&d, 100, US(3000)); detector_tick(&d, &cfg);
	fill(&d, 100, US(50));   detector_tick(&d, &cfg);	/* breaks the streak */
	fill(&d, 100, US(3000)); detector_tick(&d, &cfg);
	fill(&d, 100, US(3000)); CHECK(detector_tick(&d, &cfg) == STATE_NORMAL);
	fill(&d, 100, US(3000)); CHECK(detector_tick(&d, &cfg) == STATE_PRESSURE);
}

static void test_exit_after_n_lo(void)
{
	struct detector_state d = { .state = STATE_PRESSURE };

	for (__u32 w = 1; w < cfg.n_lo; w++) {
		fill(&d, 100, US(100));
		CHECK(detector_tick(&d, &cfg) == STATE_PRESSURE);
	}
	fill(&d, 100, US(100));
	CHECK(detector_tick(&d, &cfg) == STATE_NORMAL);
}

static void test_lo_streak_resets_on_mid_wait(void)
{
	struct detector_state d = { .state = STATE_PRESSURE };

	for (__u32 w = 1; w < cfg.n_lo; w++) {
		fill(&d, 100, US(100));
		detector_tick(&d, &cfg);
	}
	fill(&d, 100, US(1500));		/* between t_lo and t_hi: not "low" */
	CHECK(detector_tick(&d, &cfg) == STATE_PRESSURE);
	fill(&d, 100, US(100));
	CHECK(detector_tick(&d, &cfg) == STATE_PRESSURE);	/* streak restarted */
}

static void test_hysteresis_no_flap(void)
{
	struct detector_state d = {0};

	for (int w = 0; w < 100; w++) {
		fill(&d, 100, (w & 1) ? US(100) : US(3000));
		detector_tick(&d, &cfg);
	}
	CHECK(d.nr_transitions <= 1);
}

static void test_no_samples_decays_to_normal(void)
{
	struct detector_state d = { .state = STATE_PRESSURE };

	for (__u32 w = 1; w < cfg.n_lo; w++)
		CHECK(detector_tick(&d, &cfg) == STATE_PRESSURE);
	CHECK(detector_tick(&d, &cfg) == STATE_NORMAL);	/* Review Focus 1 */
}

static void test_last_p95_recorded(void)
{
	struct detector_state d = {0};

	fill(&d, 100, US(3000));
	detector_tick(&d, &cfg);
	CHECK(d.last_p95_ns == US(2000));
}

int main(void)
{
	test_p95_empty();
	test_p95_all_low();
	test_p95_bucket_lower_bound();
	test_enter_after_n_hi();
	test_hi_streak_resets();
	test_exit_after_n_lo();
	test_lo_streak_resets_on_mid_wait();
	test_hysteresis_no_flap();
	test_no_samples_decays_to_normal();
	test_last_p95_recorded();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_detector: ok\n");
	return 0;
}

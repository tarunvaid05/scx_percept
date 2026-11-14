#include <stdio.h>
#include "guard.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_guard_flags_at_threshold(void)
{
	struct guard_state g = { 0 };

	for (int i = 0; i < 7; i++)
		CHECK(guard_update(&g, 1, 8, 4) == 0);
	CHECK(g.full_slices == 7 && g.cpu_bound == 0);
	CHECK(guard_update(&g, 1, 8, 4) == 1);
	CHECK(g.cpu_bound == 1);
	CHECK(guard_update(&g, 1, 8, 4) == 1);	/* stays flagged */
}

/* A short slice before the flag is set resets the exhausted streak. */
static void test_guard_resets_on_sleep(void)
{
	struct guard_state g = { 0 };

	for (int i = 0; i < 5; i++)
		guard_update(&g, 1, 8, 4);
	CHECK(guard_update(&g, 0, 8, 4) == 0);
	CHECK(g.full_slices == 0);
	for (int i = 0; i < 7; i++)
		CHECK(guard_update(&g, 1, 8, 4) == 0);
}

/* clear_threshold 1: the old behaviour, one short slice clears the flag. */
static void test_guard_clears_flag_on_sleep(void)
{
	struct guard_state g = { 0 };

	for (int i = 0; i < 8; i++)
		guard_update(&g, 1, 8, 1);
	CHECK(g.cpu_bound == 1);
	CHECK(guard_update(&g, 0, 8, 1) == 0);
	CHECK(g.cpu_bound == 0 && g.full_slices == 0 && g.short_slices == 0);
}

static void test_guard_counter_saturates(void)
{
	struct guard_state g = { .full_slices = 0xffffffffu, .cpu_bound = 1 };

	CHECK(guard_update(&g, 1, 8, 4) == 1);
	CHECK(g.full_slices == 0xffffffffu);		/* no wrap to 0 */
}

/* I1: exhaustion is judged by time on CPU, not by the kernel-zeroed slice. */
static void test_guard_exhausted_by_runtime(void)
{
	CHECK(guard_slice_exhausted(1000000, 1000000) == 1);	/* ran the full slice */
	CHECK(guard_slice_exhausted(1200000, 1000000) == 1);	/* tick granularity overrun */
	CHECK(guard_slice_exhausted(300000, 1000000) == 0);	/* preempted early: not exhausted */
	CHECK(guard_slice_exhausted(0, 1000000) == 0);
}

/* A flagged task needs clear_threshold consecutive short slices to clear. */
static void test_guard_clear_needs_n_short(void)
{
	struct guard_state g = { 0 };

	for (int i = 0; i < 8; i++)
		guard_update(&g, 1, 8, 4);
	CHECK(g.cpu_bound == 1);
	for (int i = 0; i < 3; i++)
		CHECK(guard_update(&g, 0, 8, 4) == 1);	/* preempt kicks: still flagged */
	CHECK(guard_update(&g, 1, 8, 4) == 1 && g.short_slices == 0);	/* full slice resets the short streak */
	for (int i = 0; i < 3; i++)
		CHECK(guard_update(&g, 0, 8, 4) == 1);
	CHECK(guard_update(&g, 0, 8, 4) == 0);		/* 4th consecutive short slice clears */
	CHECK(g.cpu_bound == 0 && g.full_slices == 0 && g.short_slices == 0);
}

static void test_guard_short_streak_only_counts_when_flagged(void)
{
	struct guard_state g = { 0 };

	for (int i = 0; i < 5; i++)
		guard_update(&g, 0, 8, 4);
	CHECK(g.short_slices == 0 && g.cpu_bound == 0);
}

/* Fork: the child starts with the parent's flag and exhausted streak. */
static void test_guard_inherit_copies_flag(void)
{
	struct guard_state parent = { .full_slices = 9, .short_slices = 2, .cpu_bound = 1 }, child;
	struct guard_state calm = { .full_slices = 3 }, c2;

	guard_inherit(&child, &parent);
	CHECK(child.cpu_bound == 1 && child.full_slices == 9 && child.short_slices == 0);
	guard_inherit(&c2, &calm);
	CHECK(c2.cpu_bound == 0 && c2.full_slices == 3 && c2.short_slices == 0);
}

int main(void)
{
	test_guard_exhausted_by_runtime();
	test_guard_flags_at_threshold();
	test_guard_resets_on_sleep();
	test_guard_clears_flag_on_sleep();
	test_guard_counter_saturates();
	test_guard_clear_needs_n_short();
	test_guard_short_streak_only_counts_when_flagged();
	test_guard_inherit_copies_flag();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_guard: ok\n");
	return 0;
}

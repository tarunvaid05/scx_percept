#include <stdio.h>
#include "guard.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_guard_flags_at_threshold(void)
{
	__u32 full = 0;
	__u8 flag = 0;

	for (int i = 0; i < 7; i++)
		CHECK(guard_update(&full, &flag, 1, 8) == 0);
	CHECK(full == 7 && flag == 0);
	CHECK(guard_update(&full, &flag, 1, 8) == 1);
	CHECK(flag == 1);
	CHECK(guard_update(&full, &flag, 1, 8) == 1);	/* stays flagged */
}

static void test_guard_resets_on_sleep(void)
{
	__u32 full = 0;
	__u8 flag = 0;

	for (int i = 0; i < 5; i++)
		guard_update(&full, &flag, 1, 8);
	CHECK(guard_update(&full, &flag, 0, 8) == 0);
	CHECK(full == 0);
	for (int i = 0; i < 7; i++)
		CHECK(guard_update(&full, &flag, 1, 8) == 0);
}

static void test_guard_clears_flag_on_sleep(void)
{
	__u32 full = 0;
	__u8 flag = 0;

	for (int i = 0; i < 8; i++)
		guard_update(&full, &flag, 1, 8);
	CHECK(flag == 1);
	CHECK(guard_update(&full, &flag, 0, 8) == 0);
	CHECK(flag == 0 && full == 0);
}

static void test_guard_counter_saturates(void)
{
	__u32 full = 0xffffffffu;
	__u8 flag = 1;

	CHECK(guard_update(&full, &flag, 1, 8) == 1);
	CHECK(full == 0xffffffffu);		/* no wrap to 0 */
}

/* I1: exhaustion is judged by time on CPU, not by the kernel-zeroed slice. */
static void test_guard_exhausted_by_runtime(void)
{
	CHECK(guard_slice_exhausted(1000000, 1000000) == 1);	/* ran the full slice */
	CHECK(guard_slice_exhausted(1200000, 1000000) == 1);	/* tick granularity overrun */
	CHECK(guard_slice_exhausted(300000, 1000000) == 0);	/* preempted early: not exhausted */
	CHECK(guard_slice_exhausted(0, 1000000) == 0);
}

int main(void)
{
	test_guard_exhausted_by_runtime();
	test_guard_flags_at_threshold();
	test_guard_resets_on_sleep();
	test_guard_clears_flag_on_sleep();
	test_guard_counter_saturates();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_guard: ok\n");
	return 0;
}

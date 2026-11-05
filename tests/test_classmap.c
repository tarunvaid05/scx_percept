/* Task 3: shared classification helpers (header-only, BPF + userspace). */
#include <stdio.h>
#include <string.h>
#include "scx_percept.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_infra_comm_match(void)
{
	CHECK(is_infra_comm("pipewire") == 1);
	CHECK(is_infra_comm("pipewire-pulse") == 1);
	CHECK(is_infra_comm("gnome-shell") == 1);
	CHECK(is_infra_comm("mutter-x11-frames") == 1);	/* 17 chars, truncated to 15 by kernel */
	CHECK(is_infra_comm("chrome") == 0);
	CHECK(is_infra_comm("pipewir") == 0);		/* prefix is not a match */
	CHECK(is_infra_comm("") == 0);
}

static void test_stale_entry_is_background(void)
{
	struct class_entry stale = { .cls = CLASS_PERCEPTIBLE, .set_ns = 0 };
	struct class_entry fresh = { .cls = CLASS_PERCEPTIBLE, .set_ns = 2000000000ULL };
	struct class_entry bg = { .cls = CLASS_BACKGROUND, .set_ns = 5900000000ULL };

	CHECK(entry_class(&stale, 6000000000ULL, 5000000000ULL) == CLASS_BACKGROUND);
	CHECK(entry_class(&fresh, 6000000000ULL, 5000000000ULL) == CLASS_PERCEPTIBLE);
	CHECK(entry_class(&bg, 6000000000ULL, 5000000000ULL) == CLASS_BACKGROUND);
	/* boundary: exactly stale_ns old is still fresh */
	CHECK(entry_class(&fresh, 7000000000ULL, 5000000000ULL) == CLASS_PERCEPTIBLE);
	CHECK(entry_class(&fresh, 7000000001ULL, 5000000000ULL) == CLASS_BACKGROUND);
}

/* I2: kthreads and the scheduler daemon itself are PERCEPTIBLE regardless of class_map. */
static void test_always_perceptible(void)
{
	CHECK(is_always_perceptible(PERCEPT_PF_KTHREAD, 42, 1000, 0) == 1);	/* kthread */
	CHECK(is_always_perceptible(0, 1000, 1000, 0) == 1);			/* daemon */
	CHECK(is_always_perceptible(0, 42, 1000, 1) == 1);			/* INFRA */
	CHECK(is_always_perceptible(0, 42, 1000, 0) == 0);
	CHECK(is_always_perceptible(0, 0, 0, 0) == 0);				/* daemon_tgid unset never matches */
}

int main(void)
{
	test_always_perceptible();
	test_infra_comm_match();
	test_stale_entry_is_background();
	if (failures) {
		fprintf(stderr, "%d failure(s)\n", failures);
		return 1;
	}
	printf("test_classmap: ok\n");
	return 0;
}

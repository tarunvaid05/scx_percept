#include <stdio.h>
#include "pidset.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_add_sorted_unique(void)
{
	struct pidset s;

	pidset_clear(&s);
	CHECK(pidset_add(&s, 30) == 1);
	CHECK(pidset_add(&s, 10) == 1);
	CHECK(pidset_add(&s, 20) == 1);
	CHECK(pidset_add(&s, 20) == 0);
	CHECK(s.n == 3 && s.pids[0] == 10 && s.pids[1] == 20 && s.pids[2] == 30);
	CHECK(pidset_has(&s, 20) && !pidset_has(&s, 25));
}

static void test_diff(void)
{
	struct pidset prev, cur, added, removed;

	pidset_clear(&prev); pidset_clear(&cur);
	pidset_add(&prev, 1); pidset_add(&prev, 2); pidset_add(&prev, 3);
	pidset_add(&cur, 2); pidset_add(&cur, 3); pidset_add(&cur, 4);
	pidset_diff(&prev, &cur, &added, &removed);
	CHECK(added.n == 1 && added.pids[0] == 4);
	CHECK(removed.n == 1 && removed.pids[0] == 1);
	pidset_diff(&cur, &cur, &added, &removed);
	CHECK(added.n == 0 && removed.n == 0);
	pidset_diff(&prev, &cur, NULL, NULL);	/* must not crash */
}

int main(void)
{
	test_add_sorted_unique();
	test_diff();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_pidset: ok\n");
	return 0;
}

#include <stdio.h>
#include "translog.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_translog_push_drain(void)
{
	struct translog l = { 0 };
	struct translog_entry out[8];
	__u64 seen = 0, lost = 0;

	translog_push(&l, 100, 1);
	translog_push(&l, 200, 0);
	translog_push(&l, 300, 1);
	CHECK(translog_drain(&l, &seen, out, 8, &lost) == 3);
	CHECK(lost == 0 && seen == 3);
	CHECK(out[0].ts_ns == 100 && out[0].state == 1);
	CHECK(out[1].ts_ns == 200 && out[1].state == 0);
	CHECK(out[2].ts_ns == 300 && out[2].state == 1);
	CHECK(translog_drain(&l, &seen, out, 8, &lost) == 0);
	CHECK(seen == 3);
}

static void test_translog_overflow(void)
{
	struct translog l = { 0 };
	static struct translog_entry out[512];
	__u64 seen = 0, lost = 0;
	int n;

	for (int i = 0; i < 300; i++)
		translog_push(&l, 1000 + i, i & 1);
	n = translog_drain(&l, &seen, out, 512, &lost);
	CHECK(n == TRANSLOG_SIZE);
	CHECK(lost == 300 - TRANSLOG_SIZE);			/* 44 oldest overwritten */
	CHECK(out[0].ts_ns == 1000 + 44);			/* first survivor */
	CHECK(out[n - 1].ts_ns == 1000 + 299);
	CHECK(seen == 300);
}

static void test_translog_drain_max(void)
{
	struct translog l = { 0 };
	struct translog_entry out[4];
	__u64 seen = 0, lost = 0;

	for (int i = 0; i < 10; i++)
		translog_push(&l, i, 0);
	CHECK(translog_drain(&l, &seen, out, 4, &lost) == 4 && seen == 4 && out[3].ts_ns == 3);
	CHECK(translog_drain(&l, &seen, out, 4, &lost) == 4 && seen == 8 && out[0].ts_ns == 4);
	CHECK(translog_drain(&l, &seen, out, 4, &lost) == 2 && seen == 10 && out[1].ts_ns == 9);
	CHECK(lost == 0);
}

int main(void)
{
	test_translog_push_drain();
	test_translog_overflow();
	test_translog_drain_max();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_translog: ok\n");
	return 0;
}

#include <stdio.h>
#include "budget.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define MS(x) ((__u64)(x) * 1000000ULL)

static void test_refill_rate(void)
{
	struct budget b = { .last_refill_ns = MS(100) };

	budget_refill(&b, MS(105), 25, 12, MS(10));	/* 5 ms elapsed -> 15 ms */
	CHECK(b.tokens_ns == MS(15));
	budget_refill(&b, MS(110), 25, 12, MS(10));	/* +5 ms -> 30 ms */
	CHECK(b.tokens_ns == MS(30));
	CHECK(b.last_refill_ns == MS(110));
}

static void test_cap(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(1000), 25, 12, MS(10));	/* 1 s elapsed since 0 */
	CHECK(b.cap_ns == MS(30));
	CHECK(b.tokens_ns == b.cap_ns);
}

static void test_take_sufficient(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(10), 25, 12, MS(10));	/* 30 ms */
	CHECK(budget_take(&b, MS(20)) == 1);
	CHECK(b.tokens_ns == MS(10));
}

static void test_take_insufficient(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(10), 25, 12, MS(10));	/* 30 ms */
	CHECK(budget_take(&b, MS(31)) == 0);
	CHECK(b.tokens_ns == MS(30));
	CHECK(budget_take(&b, MS(30)) == 1);		/* exact amount is allowed */
	CHECK(budget_take(&b, 1) == 0);
}

static void test_clock_going_backwards_is_harmless(void)
{
	struct budget b = { .last_refill_ns = MS(10) };

	budget_refill(&b, MS(5), 25, 12, MS(10));
	CHECK(b.tokens_ns == 0);
	CHECK(b.last_refill_ns == MS(10));
}

/* I1: a dispatch pays slice_ns up front; stopping returns the unused part. */
static void test_settle_refunds_unused(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(10), 25, 12, MS(10));	/* 30 ms */
	CHECK(budget_take(&b, MS(20)) == 1);		/* 10 ms left */
	budget_settle(&b, MS(20), MS(5));		/* ran 5 of 20 -> +15 */
	CHECK(b.tokens_ns == MS(25));
}

static void test_settle_caps_at_cap(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(10), 25, 12, MS(10));	/* 30 ms = cap */
	budget_settle(&b, MS(20), 0);			/* never ran: refund 20, capped */
	CHECK(b.tokens_ns == MS(30));
}

static void test_settle_overrun_refunds_nothing(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(10), 25, 12, MS(10));
	CHECK(budget_take(&b, MS(20)) == 1);
	budget_settle(&b, MS(20), MS(25));		/* ran longer than paid (preempt lag) */
	CHECK(b.tokens_ns == MS(10));
}

static void test_settle_unpaid_floor_dispatch_refunds_nothing(void)
{
	struct budget b = {0};

	budget_refill(&b, MS(10), 25, 12, MS(10));
	budget_settle(&b, 0, 0);			/* floor dispatch: paid 0, ran 0 */
	CHECK(b.tokens_ns == MS(30));
}

int main(void)
{
	test_refill_rate();
	test_settle_refunds_unused();
	test_settle_caps_at_cap();
	test_settle_overrun_refunds_nothing();
	test_settle_unpaid_floor_dispatch_refunds_nothing();
	test_cap();
	test_take_sufficient();
	test_take_insufficient();
	test_clock_going_backwards_is_harmless();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_budget: ok\n");
	return 0;
}

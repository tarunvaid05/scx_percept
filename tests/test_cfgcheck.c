#include <stdio.h>
#include <string.h>
#include "cfgcheck.h"

static int failures;
#define CHECK(cond) do { if (!(cond)) { failures++; \
	fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static void test_parse_u64(void)
{
	__u64 v = 7;

	CHECK(parse_u64("1000", &v) == 0 && v == 1000);
	CHECK(parse_u64("0", &v) == 0 && v == 0);
	CHECK(parse_u64("abc", &v) == -1);
	CHECK(parse_u64("12x", &v) == -1);
	CHECK(parse_u64("", &v) == -1);
	CHECK(parse_u64("-5", &v) == -1);
	CHECK(parse_u64(NULL, &v) == -1);
}

static void test_cfg_validate(void)
{
	struct percept_cfg c = PERCEPT_CFG_DEFAULTS;

	CHECK(cfg_validate(&c) == NULL);
	c.t_lo_ns = c.t_hi_ns;
	CHECK(cfg_validate(&c) == NULL);		/* equal is valid: enter >= t_hi, leave < t_lo */
	c.t_lo_ns = c.t_hi_ns + 1;
	CHECK(cfg_validate(&c) && strstr(cfg_validate(&c), "t-lo-us must not exceed t-hi-us"));
	c = (struct percept_cfg)PERCEPT_CFG_DEFAULTS;
	c.budget_pct = 101;
	CHECK(cfg_validate(&c) && strstr(cfg_validate(&c), "budget-pct must be <= 100"));
	c = (struct percept_cfg)PERCEPT_CFG_DEFAULTS;
	c.guard_clear_slices = 0;
	CHECK(cfg_validate(&c) && strstr(cfg_validate(&c), "non-zero"));
	c = (struct percept_cfg)PERCEPT_CFG_DEFAULTS;
	c.n_lo = 0;
	CHECK(cfg_validate(&c) && strstr(cfg_validate(&c), "non-zero"));
}

int main(void)
{
	test_parse_u64();
	test_cfg_validate();
	if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
	printf("test_cfgcheck: ok\n");
	return 0;
}

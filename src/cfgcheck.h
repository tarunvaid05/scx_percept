/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Tuning-argument parsing and cross-field validation for the loader.
 * Header-only, userspace only (uses libc), shared with unit tests.
 */
#ifndef __CFGCHECK_H
#define __CFGCHECK_H

#include <stdlib.h>
#include <errno.h>
#include <ctype.h>
#include "scx_percept.h"

/* Whole-string unsigned decimal; 0 on success, -1 on anything else. */
static inline int parse_u64(const char *s, __u64 *out)
{
	char *end;
	unsigned long long v;

	if (!s || !*s || !isdigit((unsigned char)*s))
		return -1;
	errno = 0;
	v = strtoull(s, &end, 10);
	if (errno || *end)
		return -1;
	*out = v;
	return 0;
}

/* NULL when valid, else a static message naming the offending option(s). */
static inline const char *cfg_validate(const struct percept_cfg *c)
{
	if (!c->n_hi || !c->n_lo || !c->window_ns || !c->weight_boost ||
	    !c->guard_slices || !c->guard_clear_slices ||
	    !c->slice_percept_ns || !c->slice_bg_ns || !c->slice_bg_pressure_ns)
		return "n-hi, n-lo, window-us, weight-boost, guard-slices, guard-clear-slices and slices must be non-zero";
	if (c->budget_pct > 100)
		return "budget-pct must be <= 100";
	if (c->t_lo_ns > c->t_hi_ns)	/* equal is fine: enter at p95 >= t_hi, leave at p95 < t_lo */
		return "t-lo-us must not exceed t-hi-us";
	return NULL;
}

#endif /* __CFGCHECK_H */

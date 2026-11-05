/* SPDX-License-Identifier: GPL-2.0 */
/*
 * scx_percept: perceptibility-aware sched_ext scheduler.
 *
 * Task 1 skeleton: a single shared FIFO DSQ, no policy yet. Structure follows
 * the kernel's tools/sched_ext/scx_simple.bpf.c.
 */
#include <scx/common.bpf.h>
#include "scx_percept.h"

char _license[] SEC("license") = "GPL";

UEI_DEFINE(uei);

/*
 * Built-in DSQs such as SCX_DSQ_GLOBAL cannot be used as priority queues, so a
 * custom DSQ with id 0 is created in ops.init and used for everything.
 */
#define DSQ_SHARED 0

struct percept_cfg cfg = PERCEPT_CFG_DEFAULTS;
struct percept_stats stats;

s32 BPF_STRUCT_OPS(percept_select_cpu, struct task_struct *p, s32 prev_cpu, u64 wake_flags)
{
	bool is_idle = false;
	s32 cpu;

	cpu = scx_bpf_select_cpu_dfl(p, prev_cpu, wake_flags, &is_idle);
	if (is_idle)
		scx_bpf_dsq_insert(p, SCX_DSQ_LOCAL, SCX_SLICE_DFL, 0);

	return cpu;
}

void BPF_STRUCT_OPS(percept_enqueue, struct task_struct *p, u64 enq_flags)
{
	/* Temporary (Task 1 only): visible proof the callback runs. */
	bpf_printk("scx_percept enqueue pid=%d", p->pid);
	__sync_fetch_and_add(&stats.nr_enq_bg, 1);

	scx_bpf_dsq_insert(p, DSQ_SHARED, SCX_SLICE_DFL, enq_flags);
}

void BPF_STRUCT_OPS(percept_dispatch, s32 cpu, struct task_struct *prev)
{
	scx_bpf_dsq_move_to_local(DSQ_SHARED, 0);
}

s32 BPF_STRUCT_OPS_SLEEPABLE(percept_init)
{
	int ret;

	ret = scx_bpf_create_dsq(DSQ_SHARED, -1);
	if (ret) {
		scx_bpf_error("failed to create DSQ %d (%d)", DSQ_SHARED, ret);
		return ret;
	}

	return 0;
}

void BPF_STRUCT_OPS(percept_exit, struct scx_exit_info *ei)
{
	UEI_RECORD(uei, ei);
}

SCX_OPS_DEFINE(percept_ops,
	       .select_cpu		= (void *)percept_select_cpu,
	       .enqueue			= (void *)percept_enqueue,
	       .dispatch		= (void *)percept_dispatch,
	       .init			= (void *)percept_init,
	       .exit			= (void *)percept_exit,
	       .name			= "percept");

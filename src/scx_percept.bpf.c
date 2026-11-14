/* SPDX-License-Identifier: GPL-2.0 */
/*
 * scx_percept: perceptibility-aware sched_ext scheduler.
 *
 * NORMAL state: one shared vtime-ordered DSQ. Perceptible tasks get a short
 * slice (1 ms) and a weight boost (4x); background tasks a long slice (10 ms).
 *
 * PRESSURE state (detector says perceptible tasks are waiting too long):
 * perceptible tasks go to a strict-priority DSQ consumed first, wakeups
 * preempt a CPU running background work, and background dispatch is limited
 * by a token bucket (cfg.budget_pct of all CPUs) with a per-task progress
 * floor (one dispatch per cfg.floor_ns).
 */
#include <scx/common.bpf.h>
#include "scx_percept.h"
#include "detector.h"
#include "budget.h"
#include "guard.h"
#include "translog.h"

char _license[] SEC("license") = "GPL";

UEI_DEFINE(uei);

/*
 * Built-in DSQs such as SCX_DSQ_GLOBAL cannot be used as priority queues, so a
 * custom DSQ with id 0 is created in ops.init and used for everything.
 */
#define DSQ_SHARED	0	/* vtime-ordered, everyone in NORMAL; background in PRESSURE */
#define DSQ_PERCEPT	1	/* vtime-ordered, perceptible tasks in PRESSURE */

#define CLS_NONE	2	/* cpu_ctx.running_cls: idle or unknown */
#define MAX_CPUS	256
#define DISPATCH_SCAN	8	/* background candidates examined per dispatch */

struct percept_cfg cfg = PERCEPT_CFG_DEFAULTS;
struct percept_stats stats;

static u64 vtime_now;
struct detector_state det;		/* read by userspace for the stats line */
struct translog translog;		/* state changes, drained by userspace */

struct window_timer {
	struct bpf_timer timer;
};

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, 1);
	__type(key, u32);
	__type(value, struct window_timer);
} window_timer_map SEC(".maps");
const volatile bool trace_enqueue;	/* --trace: bpf_printk per enqueue */
const volatile bool no_infra_list;	/* --no-infra-list: ablation */
const volatile u32 daemon_tgid;		/* the loader itself: always PERCEPTIBLE */

/* tgid -> class, written by userspace (focus/audio pollers, --mark-pid). */
struct {
	__uint(type, BPF_MAP_TYPE_HASH);
	__uint(max_entries, 65536);
	__type(key, u32);
	__type(value, struct class_entry);
} class_map SEC(".maps");

struct task_ctx {
	u32	cls;		/* class at last enqueue */
	u64	slice_ns;	/* slice handed out at last dispatch */
	u64	paid_ns;	/* budget tokens taken for the current dispatch (PRESSURE, background) */
	u64	enq_ns;		/* last enqueue timestamp */
	u64	last_run_ns;	/* last time the task went on-CPU (floor) */
	struct guard_state guard;	/* CPU-bound guard (Task 8) */
	u8	infra;		/* permanent: comm on the INFRA list */
};

struct {
	__uint(type, BPF_MAP_TYPE_TASK_STORAGE);
	__uint(map_flags, BPF_F_NO_PREALLOC);
	__type(key, int);
	__type(value, struct task_ctx);
} task_ctx_stor SEC(".maps");

static struct task_ctx *lookup_task_ctx(struct task_struct *p)
{
	return bpf_task_storage_get(&task_ctx_stor, p, 0, 0);
}

struct cpu_ctx {
	u32 running_cls;	/* class of the current task, CLS_NONE if idle */
};

struct {
	__uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
	__uint(max_entries, 1);
	__type(key, u32);
	__type(value, struct cpu_ctx);
} cpu_ctx_map SEC(".maps");

static struct cpu_ctx *lookup_cpu_ctx(s32 cpu)
{
	u32 key = 0;

	return bpf_map_lookup_percpu_elem(&cpu_ctx_map, &key, cpu);
}

static void set_running_cls(s32 cpu, u32 cls)
{
	struct cpu_ctx *cctx = lookup_cpu_ctx(cpu);

	if (cctx)
		cctx->running_cls = cls;
}

/* Background token bucket, shared by all CPUs. */
struct budget_slot {
	struct bpf_spin_lock lock;
	struct budget b;
};

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, 1);
	__type(key, u32);
	__type(value, struct budget_slot);
} budget_map SEC(".maps");

static u32 nr_cpus;

static bool in_pressure(void)
{
	return det.state == STATE_PRESSURE;
}

/* Refill, then try to take @ns for one background dispatch. */
static bool budget_try_take(u64 ns)
{
	struct budget_slot *bs;
	u32 key = 0;
	u64 now = bpf_ktime_get_ns();
	int ok;

	bs = bpf_map_lookup_elem(&budget_map, &key);
	if (!bs)
		return true;
	bpf_spin_lock(&bs->lock);
	budget_refill(&bs->b, now, cfg.budget_pct, nr_cpus, cfg.window_ns);
	ok = budget_take(&bs->b, ns);
	bpf_spin_unlock(&bs->lock);
	return ok;
}

/* Return the unused part of a paid dispatch (@paid_ns taken, @ran_ns used). */
static void budget_settle_locked(u64 paid_ns, u64 ran_ns)
{
	struct budget_slot *bs;
	u32 key = 0;

	bs = bpf_map_lookup_elem(&budget_map, &key);
	if (!bs)
		return;
	bpf_spin_lock(&bs->lock);
	budget_settle(&bs->b, paid_ns, ran_ns);
	bpf_spin_unlock(&bs->lock);
}

/*
 * INFRA membership is a property of the process, so match the thread group
 * leader's comm: pipewire's data-loop threads and gnome-shell's workers have
 * their own comms and must inherit the flag.
 */
static void refresh_infra(struct task_struct *p, struct task_ctx *tctx)
{
	char comm[PERCEPT_COMM_LEN];

	if (no_infra_list) {
		tctx->infra = 0;
		return;
	}
	if (BPF_CORE_READ_STR_INTO(&comm, p, group_leader, comm) < 0)
		return;
	tctx->infra = is_infra_comm(comm);
}

static u32 task_class(struct task_struct *p)
{
	struct task_ctx *tctx = lookup_task_ctx(p);
	struct class_entry *e;
	u32 tgid = p->tgid;

	if (is_always_perceptible(p->flags, tgid, daemon_tgid, tctx && tctx->infra))
		return CLASS_PERCEPTIBLE;
	e = bpf_map_lookup_elem(&class_map, &tgid);
	if (!e)
		return CLASS_BACKGROUND;
	return entry_class(e, bpf_ktime_get_ns(), cfg.stale_ns);
}

static u64 class_slice(u32 cls)
{
	if (cls == CLASS_PERCEPTIBLE)
		return cfg.slice_percept_ns;
	return in_pressure() ? cfg.slice_bg_pressure_ns : cfg.slice_bg_ns;
}

/* Perceptible, not CPU-bound: gets the strict queue and preemption in PRESSURE. */
static bool strict_eligible(const struct task_ctx *tctx, u32 cls)
{
	return cls == CLASS_PERCEPTIBLE && tctx && !tctx->guard.cpu_bound;
}

/* Kick one CPU currently running background work so @p can take it. */
static void preempt_a_background_cpu(void)
{
	s32 cpu;

	bpf_for(cpu, 0, nr_cpus) {
		struct cpu_ctx *cctx;

		if (cpu >= MAX_CPUS)
			break;
		cctx = lookup_cpu_ctx(cpu);
		if (cctx && cctx->running_cls == CLASS_BACKGROUND) {
			scx_bpf_kick_cpu(cpu, SCX_KICK_PREEMPT);
			return;
		}
	}
}

/* Classify @p, remember class, slice and queue time in its task_ctx, return the slice. */
static u64 classify(struct task_struct *p, u32 *cls_out)
{
	struct task_ctx *tctx = lookup_task_ctx(p);
	u32 cls = task_class(p);
	u64 slice = class_slice(cls);

	if (tctx) {
		tctx->cls = cls;
		tctx->slice_ns = slice;
		tctx->paid_ns = 0;
		tctx->enq_ns = bpf_ktime_get_ns();
	}
	*cls_out = cls;
	return slice;
}

static void count_enqueue(u32 cls)
{
	if (cls == CLASS_PERCEPTIBLE)
		__sync_fetch_and_add(&stats.nr_enq_percept, 1);
	else
		__sync_fetch_and_add(&stats.nr_enq_bg, 1);
}

/*
 * Background work under PRESSURE must pass through the budget in dispatch;
 * everything else may be handed straight to a CPU.
 */
static bool may_bypass_budget(u32 cls)
{
	return !in_pressure() || cls == CLASS_PERCEPTIBLE;
}

s32 BPF_STRUCT_OPS(percept_select_cpu, struct task_struct *p, s32 prev_cpu, u64 wake_flags)
{
	bool is_idle = false;
	s32 cpu;

	cpu = scx_bpf_select_cpu_dfl(p, prev_cpu, wake_flags, &is_idle);
	if (is_idle) {
		u32 cls;
		u64 slice = classify(p, &cls);

		/* Background in PRESSURE is not direct-dispatched: ops.enqueue queues it for the budget. */
		if (may_bypass_budget(cls)) {
			count_enqueue(cls);
			scx_bpf_dsq_insert(p, SCX_DSQ_LOCAL, slice, 0);
		}
	} else if (in_pressure()) {
		struct task_ctx *tctx = lookup_task_ctx(p);

		if (strict_eligible(tctx, task_class(p)))
			preempt_a_background_cpu();
	}

	return cpu;
}

void BPF_STRUCT_OPS(percept_enqueue, struct task_struct *p, u64 enq_flags)
{
	u32 cls;
	u64 slice = classify(p, &cls);
	u64 vtime = p->scx.dsq_vtime;

	if (trace_enqueue)
		bpf_printk("scx_percept enqueue pid=%d cls=%u", p->pid, cls);
	count_enqueue(cls);

	/* Limit the credit an idle task can bank to one slice (anti-starvation). */
	if (time_before(vtime, vtime_now - slice))
		vtime = vtime_now - slice;

	/*
	 * SCX_ENQ_LAST (SCX_OPS_ENQ_LAST): the CPU found nothing else and would
	 * idle with @p queued. Keep it running unless it is background work
	 * under PRESSURE, which must wait for the budget; the window timer
	 * kicks idle CPUs while DSQ_SHARED is non-empty, so it is picked up
	 * once tokens or the floor allow.
	 */
	if ((enq_flags & SCX_ENQ_LAST) && may_bypass_budget(cls)) {
		scx_bpf_dsq_insert(p, SCX_DSQ_LOCAL, slice, enq_flags);
		return;
	}

	if (in_pressure() && strict_eligible(lookup_task_ctx(p), cls))
		scx_bpf_dsq_insert_vtime(p, DSQ_PERCEPT, slice, vtime, enq_flags);
	else
		scx_bpf_dsq_insert_vtime(p, DSQ_SHARED, slice, vtime, enq_flags);
}

/* Moving @p to this CPU's local DSQ is only legal if @p may run here. */
static bool can_run_here(struct task_struct *p, s32 cpu)
{
	if (!bpf_cpumask_test_cpu(cpu, p->cpus_ptr))
		return false;
	if (is_migration_disabled(p) && scx_bpf_task_cpu(p) != cpu)
		return false;
	return true;
}

/*
 * PRESSURE: a background task may run only if the bucket pays for its slice,
 * or, if it has not run for cfg.floor_ns (progress floor), for one short
 * unpaid slice. Perceptible tasks in the shared queue (CPU-bound flagged
 * ones) are always eligible.
 */
static bool dispatch_shared_pressure(s32 cpu)
{
	struct task_struct *p;
	u64 now = bpf_ktime_get_ns();
	int scanned = 0;

	bpf_for_each(scx_dsq, p, DSQ_SHARED, 0) {
		struct task_ctx *tctx = lookup_task_ctx(p);
		u64 paid = 0;

		if (scanned++ >= DISPATCH_SCAN)
			break;
		if (!can_run_here(p, cpu))
			continue;
		if (tctx && tctx->cls == CLASS_BACKGROUND) {
			if (budget_try_take(tctx->slice_ns)) {
				paid = tctx->slice_ns;
			} else if (tctx->last_run_ns + cfg.floor_ns <= now) {
				tctx->slice_ns = cfg.slice_percept_ns;
				scx_bpf_dsq_move_set_slice(BPF_FOR_EACH_ITER, tctx->slice_ns);
			} else {
				__sync_fetch_and_add(&stats.nr_budget_deferred, 1);
				continue;
			}
			tctx->paid_ns = paid;
		}
		if (scx_bpf_dsq_move(BPF_FOR_EACH_ITER, p, SCX_DSQ_LOCAL, 0))
			return true;
		if (paid && tctx) {	/* move refused: give the tokens back */
			budget_settle_locked(paid, 0);
			tctx->paid_ns = 0;
		}
	}
	return false;
}

void BPF_STRUCT_OPS(percept_dispatch, s32 cpu, struct task_struct *prev)
{
	/* Always drain the strict queue first: it may hold tasks enqueued just before a transition. */
	if (scx_bpf_dsq_move_to_local(DSQ_PERCEPT, 0))
		return;
	if (in_pressure())
		dispatch_shared_pressure(cpu);
	else
		scx_bpf_dsq_move_to_local(DSQ_SHARED, 0);
}

void BPF_STRUCT_OPS(percept_running, struct task_struct *p)
{
	struct task_ctx *tctx = lookup_task_ctx(p);
	u64 now = bpf_ktime_get_ns();

	/* Global vtime only moves forward; racy across CPUs but self-correcting. */
	if (time_before(vtime_now, p->scx.dsq_vtime))
		vtime_now = p->scx.dsq_vtime;

	if (tctx) {
		tctx->last_run_ns = now;
		/* CPU-bound perceptible tasks count as background for preemption purposes. */
		set_running_cls(bpf_get_smp_processor_id(),
				strict_eligible(tctx, tctx->cls) ? CLASS_PERCEPTIBLE : CLASS_BACKGROUND);
	}

	/* Runqueue wait of perceptible, non-CPU-bound tasks feeds the detector. */
	if (tctx && tctx->cls == CLASS_PERCEPTIBLE && !tctx->guard.cpu_bound && tctx->enq_ns) {
		if (time_before(tctx->enq_ns, now))
			detector_record(&det, now - tctx->enq_ns);
		tctx->enq_ns = 0;
	}
}

/*
 * Time on CPU is measured from ops.running: p->scx.slice is zeroed by
 * SCX_KICK_PREEMPT, so it cannot distinguish a preempted task from one that
 * exhausted its slice.
 */
void BPF_STRUCT_OPS(percept_stopping, struct task_struct *p, bool runnable)
{
	struct task_ctx *tctx = lookup_task_ctx(p);
	u64 now = bpf_ktime_get_ns();
	u64 ran = 0;
	u64 weight = p->scx.weight;

	if (tctx && tctx->last_run_ns && time_before(tctx->last_run_ns, now))
		ran = now - tctx->last_run_ns;

	if (tctx && tctx->cls == CLASS_PERCEPTIBLE) {
		u8 was = tctx->guard.cpu_bound;

		/* CPU-bound guard: consecutive exhausted slices flag the task;
		 * only voluntary sleeps (!runnable) count toward clearing it. */
		if (guard_update(&tctx->guard,
				 guard_slice_exhausted(ran, tctx->slice_ns), !runnable,
				 cfg.guard_slices, cfg.guard_clear_slices) && !was) {
			__sync_fetch_and_add(&stats.nr_guard_flagged, 1);
			/* Rare (once per task): always trace, so the flagged tasks
			 * can be identified without the per-enqueue --trace noise. */
			bpf_printk("scx_percept guard pid=%d tgid=%d comm=%s",
				   p->pid, p->tgid, p->comm);
		}
		if (!tctx->guard.cpu_bound)
			weight *= cfg.weight_boost;
	}
	if (!weight)
		weight = 1;
	/* Charge execution time scaled by inverse weight. */
	p->scx.dsq_vtime += ran * 100 / weight;

	set_running_cls(bpf_get_smp_processor_id(), CLS_NONE);
	/* Background slice paid for but not used goes back to the bucket. */
	if (tctx && tctx->paid_ns) {
		budget_settle_locked(tctx->paid_ns, ran);
		tctx->paid_ns = 0;
	}
}

void BPF_STRUCT_OPS(percept_enable, struct task_struct *p)
{
	struct task_ctx *tctx = lookup_task_ctx(p);

	p->scx.dsq_vtime = vtime_now;
	/* A task that never ran is not floor-eligible at once. */
	if (tctx)
		tctx->last_run_ns = bpf_ktime_get_ns();
}

/*
 * New task (fork) or existing task at scheduler enable. Allocate task_ctx,
 * check the INFRA list, and inherit a fresh PERCEPTIBLE class_map entry from
 * the parent process so a child spawned by a focused app is perceptible
 * before the userspace tree walk sees it.
 *
 * The parent is `current`: ops.init_task(fork) runs from sched_cgroup_fork()
 * inside copy_process(), before p->real_parent is set, so p->real_parent still
 * names the forking task's own parent (the child's grandparent). For a new
 * thread `current` is a sibling thread; its tgid is the group leader's.
 */
s32 BPF_STRUCT_OPS_SLEEPABLE(percept_init_task, struct task_struct *p,
			     struct scx_init_task_args *args)
{
	struct task_ctx *tctx, *ptctx;
	struct task_struct *cur;
	struct class_entry *pe;
	u32 tgid = p->tgid, ptgid;

	tctx = bpf_task_storage_get(&task_ctx_stor, p, 0,
				    BPF_LOCAL_STORAGE_GET_F_CREATE);
	if (!tctx)
		return -ENOMEM;
	refresh_infra(p, tctx);

	if (!args->fork)
		return 0;
	cur = bpf_get_current_task_btf();
	ptgid = cur->tgid;
	if (trace_enqueue)	/* gate check: real_parent must be the grandparent here */
		bpf_printk("scx_percept fork cur=%d real_parent=%d", cur->tgid,
			   BPF_CORE_READ(p, real_parent, tgid));

	/* Guard inheritance: a child of a CPU-bound compiler is a compiler too. */
	ptctx = bpf_task_storage_get(&task_ctx_stor, cur, 0, 0);
	if (ptctx)
		guard_inherit(&tctx->guard, &ptctx->guard);

	if (p->pid != tgid)		/* thread, same process: entry already covers it */
		return 0;
	pe = bpf_map_lookup_elem(&class_map, &ptgid);
	if (pe && entry_class(pe, bpf_ktime_get_ns(), cfg.stale_ns) == CLASS_PERCEPTIBLE) {
		struct class_entry ce = { .cls = CLASS_PERCEPTIBLE, .set_ns = pe->set_ns };

		bpf_map_update_elem(&class_map, &tgid, &ce, BPF_ANY);
	}
	return 0;
}

/* Process gone: drop its class_map entry so short-lived children do not fill the map. */
void BPF_STRUCT_OPS(percept_exit_task, struct task_struct *p, struct scx_exit_task_args *args)
{
	u32 tgid = p->tgid;

	if (p->pid == tgid)
		bpf_map_delete_elem(&class_map, &tgid);
}

/* comm changes at exec: re-evaluate the INFRA flag (fork copies the parent's comm). */
SEC("tp_btf/sched_process_exec")
int BPF_PROG(percept_on_exec, struct task_struct *p, pid_t old_pid, struct linux_binprm *bprm)
{
	struct task_ctx *tctx = lookup_task_ctx(p);

	if (tctx)
		refresh_infra(p, tctx);
	return 0;
}

/* Window timer: close the detector window every cfg.window_ns. */
static int window_timerfn(void *map, int *key, struct bpf_timer *timer)
{
	u32 old = det.state, new;

	new = detector_tick(&det, &cfg);
	stats.state = new;
	if (new != old) {
		__sync_fetch_and_add(&stats.nr_transitions, 1);
		translog_push(&translog, bpf_ktime_get_ns(), new);
	}

	/*
	 * Deferred background tasks wait in DSQ_SHARED with no event to wake an
	 * idle CPU once the bucket refills, the floor expires or PRESSURE ends:
	 * nudge idle CPUs whenever the queue is non-empty.
	 */
	if (scx_bpf_dsq_nr_queued(DSQ_SHARED) > 0) {
		s32 cpu;

		bpf_for(cpu, 0, nr_cpus) {
			if (cpu >= MAX_CPUS)
				break;
			scx_bpf_kick_cpu(cpu, SCX_KICK_IDLE);
		}
	}
	bpf_timer_start(timer, cfg.window_ns, 0);
	return 0;
}

s32 BPF_STRUCT_OPS_SLEEPABLE(percept_init)
{
	struct bpf_timer *timer;
	u32 key = 0;
	int ret;

	ret = scx_bpf_create_dsq(DSQ_SHARED, -1);
	if (ret) {
		scx_bpf_error("failed to create DSQ %d (%d)", DSQ_SHARED, ret);
		return ret;
	}
	ret = scx_bpf_create_dsq(DSQ_PERCEPT, -1);
	if (ret) {
		scx_bpf_error("failed to create DSQ %d (%d)", DSQ_PERCEPT, ret);
		return ret;
	}
	nr_cpus = scx_bpf_nr_cpu_ids();
	if (nr_cpus > MAX_CPUS)
		nr_cpus = MAX_CPUS;

	timer = bpf_map_lookup_elem(&window_timer_map, &key);
	if (!timer)
		return -ESRCH;
	bpf_timer_init(timer, &window_timer_map, CLOCK_MONOTONIC);
	bpf_timer_set_callback(timer, window_timerfn);
	return bpf_timer_start(timer, cfg.window_ns, 0);
}

void BPF_STRUCT_OPS(percept_exit, struct scx_exit_info *ei)
{
	UEI_RECORD(uei, ei);
}

SCX_OPS_DEFINE(percept_ops,
	       .select_cpu		= (void *)percept_select_cpu,
	       .enqueue			= (void *)percept_enqueue,
	       .dispatch		= (void *)percept_dispatch,
	       .running			= (void *)percept_running,
	       .stopping		= (void *)percept_stopping,
	       .enable			= (void *)percept_enable,
	       .init_task		= (void *)percept_init_task,
	       .exit_task		= (void *)percept_exit_task,
	       .init			= (void *)percept_init,
	       .exit			= (void *)percept_exit,
	       .flags			= SCX_OPS_ENQ_LAST,
	       .name			= "percept");

#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

// Challenge 1, 2410721. All policies use the same queue and sched_class ABI.
static void basic_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->lab6_run_pool = NULL;
    if (rq->max_time_slice <= 0) rq->max_time_slice = MAX_TIME_SLICE;
}

static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(list_empty(&proc->run_link));
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void basic_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0 && !list_empty(&proc->run_link));
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *first(struct run_queue *rq)
{
    return list_empty(&rq->run_list) ? NULL : le2proc(list_next(&rq->run_list), run_link);
}

static void nonpreempt_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // FIFO/SJF are non-preemptive: blocking, exit or explicit yield still schedule.
    (void)rq;
    (void)proc;
}

static unsigned int burst(const struct proc_struct *p)
{
    return p->lab6_burst_estimate ? p->lab6_burst_estimate : ~0U;
}

static void sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(list_empty(&proc->run_link));
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list) {
        if (burst(proc) < burst(le2proc(le, run_link))) break;
        le = list_next(le);
    }
    // Strict comparison preserves FIFO order among equal estimates.
    list_add_before(le, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void growing_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    unsigned int base = rq->max_time_slice;
    unsigned int limit = base * 8;
    if (proc->lab6_quantum == 0) proc->lab6_quantum = base;
    else if (proc->time_slice <= 0 && proc->lab6_quantum < limit) {
        proc->lab6_quantum *= 2;
        if (proc->lab6_quantum > limit) proc->lab6_quantum = limit;
    }
    if (proc->time_slice <= 0 || (unsigned int)proc->time_slice > proc->lab6_quantum)
        proc->time_slice = proc->lab6_quantum;
    fifo_enqueue(rq, proc);
}

static void growing_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    if (proc->time_slice > 0) proc->time_slice--;
    if (proc->time_slice == 0) proc->need_resched = 1;
}

struct sched_class fifo_sched_class = {
    .name = "FIFO_scheduler", .init = basic_init, .enqueue = fifo_enqueue,
    .dequeue = basic_dequeue, .pick_next = first, .proc_tick = nonpreempt_tick,
};
struct sched_class sjf_sched_class = {
    .name = "SJF_scheduler", .init = basic_init, .enqueue = sjf_enqueue,
    .dequeue = basic_dequeue, .pick_next = first, .proc_tick = nonpreempt_tick,
};
struct sched_class growing_sched_class = {
    .name = "Growing_scheduler", .init = basic_init, .enqueue = growing_enqueue,
    .dequeue = basic_dequeue, .pick_next = first, .proc_tick = growing_tick,
};

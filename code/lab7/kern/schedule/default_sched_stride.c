#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

//lab6 function3 2411061
/*
 * Stride 调度规则：每次选择 lab6_stride 最小的进程；被选中的进程把
 * lab6_stride 增加 pass = BIG_STRIDE / priority。priority 越大，pass 越小，
 * 长期获得的 CPU 时间片越多。
 *
 * BIG_STRIDE 取 0x7FFFFFFF。只要所有进程的 priority >= 1，任意时刻
 * max(stride) - min(stride) <= max(pass) <= BIG_STRIDE，因此两个 stride 的
 * 无符号差值可以安全地解释为 int32_t 的有符号差值；即使 32 位 stride 回绕，
 * 比较结果仍然正确。
 */
#define BIG_STRIDE ((uint32_t)0x7FFFFFFF)

/* 返回 -1/0/1：stride 小的进程优先。使用有符号差值处理 32 位回绕。 */
static int
proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *p = le2proc(a, lab6_run_pool);
    struct proc_struct *q = le2proc(b, lab6_run_pool);
    int32_t diff = (int32_t)(p->lab6_stride - q->lab6_stride);
    return diff > 0 ? 1 : (diff < 0 ? -1 : 0);
}

/* 计算一次调度的步长；priority 为 0 时按 1 处理，步长至少为 1。 */
static uint32_t
stride_pass(struct proc_struct *proc)
{
    uint32_t priority = proc->lab6_priority ? proc->lab6_priority : 1;
    uint32_t pass = BIG_STRIDE / priority;
    return pass ? pass : 1;
}

static void
stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    if (rq->max_time_slice <= 0) {
        rq->max_time_slice = MAX_TIME_SLICE;
    }
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(proc->rq == NULL);
    if (proc->lab6_priority == 0) {
        proc->lab6_priority = 1;
    }
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                         &proc->lab6_run_pool,
                                         proc_stride_comp_f);
    rq->proc_num++;
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);
    assert(proc->rq == rq && rq->proc_num > 0);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                         &proc->lab6_run_pool,
                                         proc_stride_comp_f);
    rq->proc_num--;
    proc->rq = NULL;
}

static struct proc_struct *
stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL) {
        return NULL;
    }
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    proc->lab6_stride += stride_pass(proc);
    return proc;
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) {
        proc->time_slice--;
    }
    if (proc->time_slice <= 0) {
        proc->need_resched = 1;
    }
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
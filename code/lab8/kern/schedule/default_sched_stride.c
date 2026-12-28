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
    struct proc_struct *p = le2proc(a, lab6_run_pool);//由斜堆结点反推出进程 p
    struct proc_struct *q = le2proc(b, lab6_run_pool);//由斜堆结点反推出进程 q
    int32_t diff = (int32_t)(p->lab6_stride - q->lab6_stride);//转成有符号差值，兼容 32 位回绕
    return diff > 0 ? 1 : (diff < 0 ? -1 : 0);//p 的 stride 更大就排在后面
}

/* 计算一次调度的步长；priority 为 0 时按 1 处理，步长至少为 1。 */
static uint32_t
stride_pass(struct proc_struct *proc)
{
    uint32_t priority = proc->lab6_priority ? proc->lab6_priority : 1;//优先级为 0 时兜底按 1 处理，避免除零
    uint32_t pass = BIG_STRIDE / priority;//优先级越大，单次步长越小
    return pass ? pass : 1;//优先级极大导致步长为 0 时至少前进 1
}

static void
stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);//链表头自环，Stride 虽不用链表但仍需保持结构完整
    rq->lab6_run_pool = NULL;//斜堆初始为空
    rq->proc_num = 0;//可运行进程数清零
    if (rq->max_time_slice <= 0) {
        rq->max_time_slice = MAX_TIME_SLICE;//修正非法时间片上限
    }
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);//入队前队列和进程都必须有效
    assert(proc->rq == NULL);//同一进程不能重复进入就绪队列
    if (proc->lab6_priority == 0) {
        proc->lab6_priority = 1;//防止优先级为 0 导致计算 pass 时除零
    }
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;//时间片无效时重新给它一个完整时间片
    }
    proc->rq = rq;//标记该进程当前所属的运行队列
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,//把进程结点插入斜堆
                                         &proc->lab6_run_pool,//结点挂在进程自己的斜堆字段上
                                         proc_stride_comp_f);//按 stride 大小维护堆序
    rq->proc_num++;//就绪进程计数加一
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(rq != NULL && proc != NULL);//出队前队列和进程都必须有效
    assert(proc->rq == rq && rq->proc_num > 0);//确认进程确实在本队列中且计数可减
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,//从斜堆中删除指定进程结点
                                         &proc->lab6_run_pool,
                                         proc_stride_comp_f);//删除时仍需用同一个比较器恢复堆序
    rq->proc_num--;//就绪进程计数减一
    proc->rq = NULL;//运行中的进程不再属于就绪队列
}

static struct proc_struct *
stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL) {
        return NULL;//没有就绪进程时交给框架选择 idleproc
    }
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);//堆顶即 stride 最小的进程
    proc->lab6_stride += stride_pass(proc);//被选中后累加本次步长，priority 越高增长越慢
    return proc;//返回被选中的进程
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) {
        proc->time_slice--;//每来一次时钟中断消耗一格时间片
    }
    if (proc->time_slice <= 0) {
        proc->need_resched = 1;//时间片耗尽，请求在安全点重新调度
    }
}

struct sched_class stride_sched_class = {//Stride 调度策略对象
    .name = "stride_scheduler",//启动日志中显示的策略名
    .init = stride_init,//绑定队列初始化
    .enqueue = stride_enqueue,//绑定入队规则
    .dequeue = stride_dequeue,//绑定出队规则
    .pick_next = stride_pick_next,//绑定选择下一个进程的规则
    .proc_tick = stride_proc_tick,//绑定时钟节拍处理
};
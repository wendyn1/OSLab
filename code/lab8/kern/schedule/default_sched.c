#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

// lab6 function2 2410721: round-robin policy, using the common scheduling interface.
static void RR_init(struct run_queue *rq)//初始化RR的就绪队列
{
    list_init(&rq->run_list);//令双向循环链表哨兵自环
    rq->proc_num = 0;//还没有排队的进程
    rq->lab6_run_pool = NULL;//RR不使用斜堆，清掉根
    if (rq->max_time_slice <= 0) rq->max_time_slice = MAX_TIME_SLICE;//仅修正非正上限
}

static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc)//处理首次入队】唤醒或轮转
{
    assert(list_empty(&proc->run_link));//断言节点未链接，重复入队会损坏链表
    list_add_before(&rq->run_list, &proc->run_link);//插在哨兵之前，即追加到队尾
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {//仅无效或耗尽才重发，主动让出可保留余量
        proc->time_slice = rq->max_time_slice;//恢复一整个标准片
    }
    proc->rq = rq;//记录所属队列供出队核验
    rq->proc_num++;//计入等待者
}

static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc)//从队列摘下已选PCB
{
    assert(!list_empty(&proc->run_link) && proc->rq == rq && rq->proc_num > 0);//节点已链接，归属正确且计数能减
    list_del_init(&proc->run_link);//摘链后自环，下一轮可再次入队
    rq->proc_num--;//等待人数减少
    proc->rq = NULL;//运行中不再属于就绪队列
}

static struct proc_struct *RR_pick_next(struct run_queue *rq)//只选候选，不在此处摘链
{
    if (list_empty(&rq->run_list)) return NULL;//队列为空时交给调度框架回退到 idleproc
    return le2proc(list_next(&rq->run_list), run_link);//取哨兵的下一个结点，即队首进程
}

static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)//每次时钟只处理当前进程的预算
{
    if (proc->time_slice > 0) proc->time_slice--;//每个时钟节拍消耗一格时间片，避免下溢
    if (proc->time_slice == 0) proc->need_resched = 1;//到0发出调度请求，真正切换留给安全点
}

struct sched_class default_sched_class = {//RR策略对象
    .name = "RR_scheduler",//指定启动日志中的策略名
    .init = RR_init,//绑定队列初始化入口
    .enqueue = RR_enqueue,//绑定入队规则
    .dequeue = RR_dequeue,//绑定移除规则
    .pick_next = RR_pick_next,//绑定候选选择规则
    .proc_tick = RR_proc_tick,//绑定每拍记账入口
};

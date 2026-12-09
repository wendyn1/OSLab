# Lab 6 提示词与规格记录

## 成员 A：2414166 滕鑫

### A-1 前置整合：把 Lab2–Lab5 的普通实现迁移到 Lab6

```text
[PROMPT]
**任务**：修改 code/lab6 下的 kern/mm/default_pmm.c、pmm.c、kmalloc.c、kmalloc.h、vmm.c，
kern/process/proc.c、switch.S，kern/syscall/syscall.c，user/libs/syscall.c、syscall.h，
kern/trap/trap.c、trapentry.S，以及 kern/schedule/sched.c。目标是恢复物理页管理、页表、
Trap 往返、系统调用、进程创建/复制/退出/等待和上下文切换，使 lab6 能在前序实验能力上运行。
**操作要求**：必须在项目中修改实际文件，而不是只输出代码片段。保留 Lab6 新增的 PCB 调度字段、
SYS_gettime、SYS_lab6_set_priority、user/priority.c 和课程评分脚本；保留既有作者标记；
不要把 Lab5 可选的 COW 分支和独立自检迁移进来；shell 脚本使用 LF 换行。
**输出要求**：直接进行文件操作。使用下面 [RELY]、[GUARANTEE]、[SPECIFICATION] 中给出的真实定义，
不要凭记忆改写结构体或宏；不要引入无关功能。
[RELY]
struct proc_struct 中与本任务相关的字段：
    enum proc_state state; int pid; int runs; uintptr_t kstack; volatile bool need_resched;
    struct proc_struct *parent; struct mm_struct *mm; struct context context;
    struct trapframe *tf; uintptr_t pgdir; uint32_t flags; char name[PROC_NAME_LEN + 1];
    list_entry_t list_link, hash_link; int exit_code; uint32_t wait_state;
    struct proc_struct *cptr, *yptr, *optr;
    struct run_queue *rq; list_entry_t run_link; int time_slice;
    skew_heap_entry_t lab6_run_pool; uint32_t lab6_stride; uint32_t lab6_priority;
可用函数/宏：kmalloc、kfree、setup_kstack、copy_mm、copy_thread、get_pid、hash_proc、set_links、
wakeup_proc、alloc_proc、do_exit、do_wait、find_proc、list_init、list_add、list_del_init、
local_intr_save、local_intr_restore、proc_run、switch_to、SATP_MODE_SV39、flush_tlb。
Lab6 调度框架：struct sched_class 的 init/enqueue/dequeue/pick_next/proc_tick 五个回调；
sched_init 选择 sched_class 并初始化 run_queue；schedule 通过 sched_class_enqueue、
sched_class_pick_next、sched_class_dequeue 和 proc_run 完成一次调度。
[GUARANTEE]
必须实现或修改的主要接口：
static struct proc_struct *alloc_proc(void);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_exit(int error_code);
int do_wait(int pid, int *code_store);
int do_execve(const char *name, int argc, const char **argv);
void switch_to(struct context *from, struct context *to);
void schedule(void);
void wakeup_proc(struct proc_struct *proc);
void interrupt_handler(struct trapframe *tf);
void exception_handler(struct trapframe *tf);
允许增加 static 辅助函数，但不得改变上述公开接口，不得删除 Lab6 的调度入口。
[SPECIFICATION]
## 前置整合
**Pre-Condition**：lab6 模板已有 PCB 扩展字段、run_queue、sched_class、系统调用号和 user/priority.c；
前序实验的普通实现可作为参考，但 lab6 的调度相关字段必须保留。
**Post-Condition**：物理页分配/释放、页表创建/复制/切换、ELF 装载、Trap 保存/恢复、系统调用分发、
进程创建、退出、等待和上下文切换均可编译并通过后续用户程序测试；调度器仍通过 Lab6 的
sched_class 接口工作，而不是退回 Lab5 扫描 proc_list 的做法。
  **Case 1**：普通 fork 复制地址空间，不启用 COW；子进程获得独立用户页和内核栈，父进程可 wait 回收。
  **Case 2**：do_exit 先释放用户地址空间，再把当前进程置为 PROC_ZOMBIE 并唤醒父进程；不能在仍使用
  当前内核栈时释放栈。
  **Case 3**：调度路径必须在中断保护下完成入队、选择、出队和 proc_run；队列为空时选择 idleproc。
**Requirements**：保留原有内存自检和用户程序输出；不得为了通过测试而删除 assert 或跳过评分项；
所有新增/迁移代码要能被 riscv64-unknown-elf-gcc 以 -std=gnu99 -Wall 编译。
```

### A-2 更新 `alloc_proc`

```text
[PROMPT]
**任务**：修改 code/lab6/kern/process/proc.c 中标有 //lab6 function1-1 YOUR CODE update alloc_proc
的位置，完成 Lab6 对进程控制块调度字段的初始化。
**操作要求**：必须在项目中修改实际文件；保留分配失败返回 NULL 的原有行为；保留前序实验对
state、pid、pgdir、list_link、hash_link 等字段的初始化；不要在这里把进程加入运行队列。
**输出要求**：直接修改 alloc_proc 函数，保留 lab6 注释并把 YOUR CODE 替换为 2414166；
使用下面给出的真实字段，不要新增或重命名 PCB 字段。
[RELY]
struct proc_struct 的调度相关字段：
    struct run_queue *rq;              // 所属运行队列，初始为 NULL
    list_entry_t run_link;             // RR 使用的链表结点
    int time_slice;                    // 当前剩余时间片
    skew_heap_entry_t lab6_run_pool;   // Stride 使用的斜堆结点
    uint32_t lab6_stride;              // 当前 stride
    uint32_t lab6_priority;            // 优先级，默认 1
可用函数：kmalloc、memset、list_init、skew_heap_init。
[GUARANTEE]
static struct proc_struct *alloc_proc(void);
允许使用 memset 统一清零，但必须显式初始化链表结点和斜堆结点。
[SPECIFICATION]
## alloc_proc
**Pre-Condition**：PCB 尚未发布，未加入任何运行队列；kmalloc 可能成功或失败。
**Post-Condition**：成功时返回一个字段确定、可安全交给调度框架的 PCB；失败时返回 NULL。
  **Case 1（成功）**：state=PROC_UNINIT，pid=-1，pgdir=boot_pgdir_pa；list_link、hash_link、
  run_link 都初始化为独立结点；rq=NULL；time_slice=0；lab6_run_pool 的 parent/left/right 均为 NULL；
  lab6_stride=0；lab6_priority=1。
  **Case 2（失败）**：kmalloc 返回 NULL，函数返回 NULL，不触碰任何全局队列。
**Requirements**：不能删除或改写前序字段初始化；不能提前入队；时间片由具体调度类在 enqueue 时分配。
```

### A-3 更新时钟中断 `interrupt_handler`

```text
[PROMPT]
**任务**：修改 code/lab6/kern/trap/trap.c 中标有 //lab6 function1-2 YOUR CODE update interrupt_handler
的位置，把时钟节拍交给调度框架。
**操作要求**：保留实验三已有的 IRQ_S_TIMER 分支和其他中断处理路径；必须在实际文件中修改；
不要在中断处理函数中直接实现 RR 或 Stride，也不要直接调用 schedule 或 proc_run。
**输出要求**：保留 lab6 注释并把 YOUR CODE 替换为 2414166；使用下面给出的真实接口。
[RELY]
IRQ_S_TIMER、clock_set_next_event()、全局 ticks、current、sched_class_proc_tick(struct proc_struct *proc)。
sched_class_proc_tick 在 proc != idleproc 时调用当前策略的 proc_tick，在 idle 时设置 need_resched。
trap() 在返回用户态前检查 current->need_resched 并调用 schedule()。
[GUARANTEE]
void interrupt_handler(struct trapframe *tf);
[SPECIFICATION]
## interrupt_handler
**Pre-Condition**：Trap 已保存现场，tf->cause 可用；启动早期 current 可能为 NULL。
**Post-Condition**：每次时钟中断都重设下一次时钟事件并递增 ticks；current 有效时把节拍转交给
当前调度类；其他中断保持原有处理逻辑。
  **Case 1（时钟中断且 current != NULL）**：clock_set_next_event；ticks 递增；调用
  sched_class_proc_tick(current)；返回后由 trap() 的 need_resched 检查决定是否调度。
  **Case 2（时钟中断且 current == NULL）**：仍重设时钟并递增 ticks，不调用调度类。
  **Case 3（非时钟中断）**：保留原有 print_trapframe 或其他处理路径，不改变其语义。
**Requirements**：不在中断处理器内写死具体算法；不删除其他中断原因的处理；保证时钟事件持续触发。
```

## 成员 B：2410721 何熹淳

### B-1 Round Robin 调度模块

```text
[PROMPT]
**任务**：修改 code/lab6/kern/schedule/default_sched.c，在 //lab6 function2 位置实现完整的
Round Robin 调度模块，并定义 default_sched_class 接入统一调度框架。需要实现运行队列初始化、
可运行进程入队/出队、下一进程选择、时间片消耗和重新调度标记。
**操作要求**：必须在项目中修改实际文件，而不是只展示代码。保留文件已有 include 和框架代码；
只补全调度回调，不修改 proc.c、trap.c 或 sched.c 的通用流程；保留 lab6 注释并把 YOUR CODE
替换为 2410721；使用 gnu99 可编译的 C 代码。
**输出要求**：直接进行文件操作。使用下面 [RELY] 中的真实结构体、链表宏和字段；不要引入动态内存、
浮点、额外全局锁或与本模块无关的功能。
[RELY]
struct sched_class {
    const char *name;
    void (*init)(struct run_queue *rq);
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
};
struct run_queue {
    list_entry_t run_list; unsigned int proc_num; int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
struct proc_struct 的相关字段：
    struct run_queue *rq; list_entry_t run_link; int time_slice; volatile bool need_resched;
#define MAX_TIME_SLICE 5
可用接口：list_init、list_add_before、list_del_init、list_empty、list_next、le2proc、assert。
调度框架：sched_init 设置 rq->max_time_slice 并调用 sched_class->init；schedule 在当前仍可运行时
调用 enqueue，再 pick_next，选中后 dequeue，最后由 proc_run 切换；wakeup_proc 对非当前进程 enqueue。
[GUARANTEE]
必须实现或修改的接口：
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = RR_init, .enqueue = RR_enqueue, .dequeue = RR_dequeue,
    .pick_next = RR_pick_next, .proc_tick = RR_proc_tick,
};
允许添加 static 辅助函数，但不得改变上述接口和 name 字符串。
[SPECIFICATION]
## RR_init
**Pre-Condition**：rq 可写，可能刚被 memset 为 0。
**Post-Condition**：run_list 初始化为空双向链表；proc_num=0；lab6_run_pool=NULL；
max_time_slice>0，否则设为 MAX_TIME_SLICE。
## RR_enqueue
**Pre-Condition**：proc 不在任何运行队列中，proc->run_link 是独立结点。
**Post-Condition**：proc 被追加到队尾；time_slice 为 0 或超过 max_time_slice 时重置为
max_time_slice，否则保留剩余时间片；proc->rq=rq；proc_num 加一。
  **Case 1（空队列）**：插入后 run_list 只有一个结点，proc_num=1。
  **Case 2（非空队列）**：插入到 run_list 头部之前，保证先来先服务。
  **Case 3（重复入队）**：run_link 非空时 assert 失败，避免同一进程在队列中出现两次。
## RR_dequeue
**Pre-Condition**：proc 属于 rq，proc_num>0。
**Post-Condition**：用 list_del_init 删除并重新初始化 run_link；proc_num 减一；proc->rq=NULL。
  **Case 1（删除队首）**：新的队首是原第二个结点。
  **Case 2（删除唯一结点）**：run_list 恢复为空，proc_num=0。
  **Case 3（进程不属于该队列）**：assert 失败，不破坏链表。
## RR_pick_next
**Pre-Condition**：rq 已初始化。
**Post-Condition**：队列非空时返回 list_next(&rq->run_list) 对应的 proc；队列为空时返回 NULL；
本函数只观察队首，不删除结点。
## RR_proc_tick
**Pre-Condition**：proc 是当前正在运行的进程。
**Post-Condition**：time_slice>0 时减一；减到 0 时置 need_resched=1；不直接调用 schedule。
  **Case 1（时间片未耗尽）**：只减少计数，进程继续运行。
  **Case 2（时间片耗尽）**：设置 need_resched，由 trap 返回路径或 idle 循环触发调度。
## default_sched_class
**Pre-Condition**：五个回调均已实现。
**Post-Condition**：name 为 "RR_scheduler"；五个函数指针分别指向上述实现；可被 sched_init 选择。
**Requirements**：所有队列修改必须同时维护 run_link、rq、proc_num；不得在 pick_next 中出队；
不得在 proc_tick 中直接切换进程；必须能在 make grade 注入的 RR 自检中通过。
```

### B-2 Challenge 1：FIFO、SJF 与时间片递增

```text
[PROMPT]
**任务**：新增 code/lab6/kern/schedule/basic_sched.c，实现 FIFO、非抢占 SJF 和时间片递增三种
基本调度策略，并通过已有 struct sched_class 接口接入；修改 sched_init，使
-DLAB6_FIFO、-DLAB6_SJF、-DLAB6_GROWING 能选择对应调度类，默认仍保留 RR（C 合入后默认 Stride，
可用 -DLAB6_RR 选择 RR）。新增 basic_sched_test.c 和验证脚本，用相同负载定量比较等待时间、
响应时间、周转时间和调度次数。Challenge 2（CFS）不实现。
**操作要求**：必须修改实际文件；不得修改课程 grade.sh 的测试项或计分标准；不得把模拟指标冒充
真实墙钟性能；SJF 只能使用 PCB 中显式提供的 burst 估计，不得用 PID、优先级或实际运行时间冒充；
所有新增 shell 脚本使用 LF。
**输出要求**：直接进行文件操作；使用 [RELY] 中的真实字段和接口；保留 A 的框架与 C 的 Stride 文件。
[RELY]
struct proc_struct 新增字段：unsigned int lab6_burst_estimate; unsigned int lab6_quantum;
可用字段：rq、run_link、time_slice、need_resched、lab6_priority。
可用接口：list_init、list_add_before、list_del_init、list_empty、list_next、le2proc、assert；
sched_class 五回调；sched_init 中的 sched_class 选择；MAX_TIME_SLICE。
[GUARANTEE]
struct sched_class fifo_sched_class;   // name = "FIFO_scheduler"
struct sched_class sjf_sched_class;    // name = "SJF_scheduler"
struct sched_class growing_sched_class;// name = "Growing_scheduler"
void lab6_b_selftest(void);            // 可选内核测试入口
以及 basic_init、fifo_enqueue、basic_dequeue、first、nonpreempt_tick、sjf_enqueue、
growing_enqueue、growing_tick 等 static 辅助函数。
[SPECIFICATION]
## FIFO
**Pre-Condition**：进程按到达顺序进入运行队列。
**Post-Condition**：队尾入队、队首选择；proc_tick 不减少时间片、不抢占；只有阻塞、退出或主动
yield 才触发调度。
  **Case 1（长作业先到）**：长作业持续运行，后续短作业等待，体现 FIFO 的饥饿风险。
  **Case 2（作业主动让出）**：yield/阻塞后队首轮转到下一个作业。
## SJF
**Pre-Condition**：proc->lab6_burst_estimate 为已知 CPU burst；0 表示未知。
**Post-Condition**：按 burst 升序插入；burst 相同时保持到达顺序（严格小于才前插）；非抢占；
未知 burst 视为最大估计，退化为 FIFO。
  **Case 1（短作业后到）**：短作业插入到长作业之前，降低平均等待时间。
  **Case 2（持续短作业到达）**：长作业可能长期得不到 CPU，出现饥饿。
## 时间片递增
**Pre-Condition**：进程首次入队时 lab6_quantum=0。
**Post-Condition**：首次时间片为 q=max_time_slice；每次时间片耗尽后 quantum 翻倍，最大 8q；
未耗尽则保留剩余时间片；队尾轮转；proc_tick 到期设置 need_resched。
  **Case 1（短作业）**：在较小 quantum 内完成，响应较好。
  **Case 2（长作业）**：quantum 逐步增大，减少调度次数，但会增加其他作业等待。
## 定量测试
**Pre-Condition**：单 CPU、模拟 tick、零切换开销；三组负载 mixed/arrivals/cpu-heavy。
**Post-Condition**：对每个作业记录 arrival、service、first、finish、wait、response、turnaround；
wait=turnaround-service，response=first-arrival；输出 12 组策略/负载汇总。
**Requirements**：测试必须调用真实回调而不是复制算法；不得伪造日志；必须保留原始 QEMU 日志。
```

## 成员 C：2411061 牛雨萱

### C-1 Stride Scheduling 调度模块

```text
[PROMPT]
**任务**：修改 code/lab6/kern/schedule/default_sched_stride.c，在 //lab6 function3 YOUR CODE 位置
实现完整的 Stride 调度模块；并修改 code/lab6/kern/schedule/sched.c 的 sched_init，使系统默认
选择 stride_sched_class（保留 -DLAB6_RR/-DLAB6_FIFO/-DLAB6_SJF/-DLAB6_GROWING 的覆盖路径）。
Stride 模块需要实现 stride 比较、运行队列初始化、斜堆入队/出队、选择最小 stride 进程、
更新时间片和 need_resched，并定义 stride_sched_class。
**操作要求**：必须在项目中修改实际文件，而不是只展示代码。保留文件已有 include 和框架代码；
只补全 Stride 模块和 sched_init 的选择逻辑；保留 lab6 注释并把 YOUR CODE 替换为 2411061；
非必要不修改其他文件，若必须修改要写明注释和学号；使用 gnu99 可编译的 C 代码。
**输出要求**：直接进行文件操作。使用下面 [RELY] 中的真实结构体、字段和斜堆接口；
不要引入动态内存、浮点、额外全局锁或与本模块无关的功能。
[RELY]
struct sched_class {
    const char *name;
    void (*init)(struct run_queue *rq);
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
};
struct run_queue {
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;   // Stride 斜堆根，空队列为 NULL
};
struct proc_struct 的相关字段：
    struct run_queue *rq;
    list_entry_t run_link;
    int time_slice;
    volatile bool need_resched;
    skew_heap_entry_t lab6_run_pool;
    uint32_t lab6_stride;
    uint32_t lab6_priority;             // lab6_set_priority 已把 0 规范为 1
#define MAX_TIME_SLICE 5
#define le2proc(le, member) to_struct((le), struct proc_struct, member)
可用接口：
    skew_heap_init(skew_heap_entry_t *a);
    skew_heap_entry_t *skew_heap_insert(skew_heap_entry_t *a, skew_heap_entry_t *b, compare_f comp);
    skew_heap_entry_t *skew_heap_remove(skew_heap_entry_t *a, skew_heap_entry_t *b, compare_f comp);
    list_init、assert。
compare_f 的约定：返回 -1 表示 a 优先，返回 1 表示 b 优先；skew_heap_merge 只在 comp(a,b)==-1
时保留 a 为根，因此比较函数必须返回 -1/0/1，不能只返回任意正负差值。
调度框架：sched_init 设置 rq->max_time_slice 并调用 sched_class->init；schedule 先 enqueue 当前
可运行进程，再 pick_next，随后 dequeue 被选中的进程，最后 proc_run；wakeup_proc 对非当前进程
enqueue；sched_class_proc_tick 在时钟中断中调用 proc_tick。
[GUARANTEE]
必须实现或修改的接口：
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init, .enqueue = stride_enqueue, .dequeue = stride_dequeue,
    .pick_next = stride_pick_next, .proc_tick = stride_proc_tick,
};
允许添加 static 辅助函数（例如 stride_pass）和模块内宏（例如 BIG_STRIDE），
但不得改变上述接口和 name 字符串。
[SPECIFICATION]
## proc_stride_comp_f
**Pre-Condition**：a、b 分别指向某个 proc 的 lab6_run_pool 成员；两个 stride 都在 32 位无符号
整数空间中，可能已经回绕。
**Post-Condition**：返回 -1 表示 a 的 stride 更小、应优先；返回 1 表示 b 更小；相等返回 0。
  **Case 1（未回绕）**：按普通数值比较。
  **Case 2（回绕）**：用 (int32_t)(a->lab6_stride - b->lab6_stride) 的有符号结果比较；
  例如 5 与 0xFFFFFFF0 的差为 21，说明 5 在理论时间上更大。
  **Case 3（相等）**：返回 0，斜堆可任选其一作为根，不影响正确性。
## stride_init
**Pre-Condition**：rq 可写，可能刚被 memset 为 0。
**Post-Condition**：run_list 初始化为空链表；lab6_run_pool=NULL；proc_num=0；
max_time_slice>0，否则设为 MAX_TIME_SLICE。
  **Case 1（空队列）**：pick_next 返回 NULL。
## stride_enqueue
**Pre-Condition**：proc 不在任何运行队列中（proc->rq==NULL）；lab6_run_pool 可被重新初始化。
**Post-Condition**：priority 为 0 时按 1 处理；time_slice 为 0 或超过 max_time_slice 时设为
max_time_slice，否则保留；proc->rq=rq；把 lab6_run_pool 插入斜堆；proc_num 加一。
  **Case 1（首次入队）**：lab6_stride 保持 alloc_proc 设置的 0。
  **Case 2（时间片耗尽后重新入队）**：保留已经累积的 stride，只重置时间片。
  **Case 3（重复入队）**：proc->rq 非空时 assert 失败，避免同一结点插入两次。
## stride_dequeue
**Pre-Condition**：proc 属于 rq，proc_num>0；proc->lab6_run_pool 在斜堆中。
**Post-Condition**：从斜堆删除该结点；proc_num 减一；proc->rq=NULL；删除最后一个结点后
lab6_run_pool=NULL。
  **Case 1（删除根结点）**：skew_heap_remove 合并左右子树并返回新的根。
  **Case 2（删除非根结点）**：用 parent 指针把父结点的 left/right 接到合并结果上。
  **Case 3（不属于该队列）**：assert 失败，不破坏堆。
## stride_pick_next
**Pre-Condition**：rq 已初始化；斜堆可能为空。
**Post-Condition**：空堆返回 NULL；非空时取根结点对应的 proc；计算
pass=BIG_STRIDE/(priority?priority:1)，pass 至少为 1；执行 lab6_stride += pass（允许 uint32 回绕）；
返回该 proc，但不在本函数中出队。
  **Case 1（空队列）**：返回 NULL，由 schedule 选择 idleproc。
  **Case 2（priority=0）**：按 1 计算，避免除零。
  **Case 3（priority > BIG_STRIDE）**：整除结果为 0，必须提升为 1，保证每次至少前进一个单位。
## stride_proc_tick
**Pre-Condition**：proc 是当前正在运行的进程。
**Post-Condition**：time_slice>0 时减一；减到 0 时置 need_resched=1；不直接调用 schedule。
  **Case 1（未耗尽）**：继续运行。
  **Case 2（耗尽）**：设置 need_resched，由 trap 返回路径触发调度。
## stride_sched_class 与 sched_init
**Pre-Condition**：五个回调和 BIG_STRIDE 已定义；sched_init 已被调用。
**Post-Condition**：name 为 "stride_scheduler"；五个函数指针正确；sched_init 默认选择
stride_sched_class；LAB6_RR/FIFO/SJF/GROWING 宏仍能覆盖选择。
**Requirements**：
1. 必须使用有符号差值比较 stride，不能直接写 p->lab6_stride > q->lab6_stride。
2. BIG_STRIDE 取 0x7FFFFFFF；在 priority>=1 时保证任意两个 stride 的差不超过 BIG_STRIDE，
   从而落在 int32_t 可表示范围内。
3. 斜堆操作必须维护 rq->lab6_run_pool、proc_num、proc->rq 三者一致。
4. 不得动态分配内存；入队/出队为 O(log n)，pick_next 为 O(1)。
5. 完成后必须编译，运行 priority.c，分析 5 个子进程的 CPU 份额是否约为 1:2:3:4:5，
   并分析 BIG_STRIDE 边界和 stride 回绕。
```

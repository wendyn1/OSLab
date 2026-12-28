# Lab 7 提示词与规格记录

本文件记录同步互斥实验中使用四段式提示词（`[PROMPT]`、`[RELY]`、`[GUARANTEE]`、`[SPECIFICATION]`）驱动 AI 完成代码的过程。提示词只描述需求、依赖和验收条件，不直接把实现写成大段答案；生成后的代码由小组成员编译、走查并补充边界处理。

## 2411061-牛雨萱：模块一（前置整合与条件变量）

### 一-1 前置整合：把 Lab2–Lab6 的普通实现迁移到 Lab7

```text
[PROMPT]
**任务**：在 code/lab7 中恢复 Lab2–Lab6 已实现的基础能力，包括物理页管理、页表与 VMA、
Trap 保存/恢复、系统调用、进程创建/退出/等待/上下文切换、RR 调度框架，以及 Lab7 新增的
定时器和睡眠链路。必须修改项目中的真实文件，而不是只给代码片段。
**操作要求**：以 lab7 模板为基线，保留 kern/sync/sem.c、wait.c、monitor.c、check_sync.c、
kern/schedule/sched.c 中的 timer_t/add_timer/del_timer/run_timer_list、mm_struct 的 mm_sem、
proc.c 的 do_sleep 与 WT_TIMER、user/libs 的 sleep 系统调用，以及 tools/test_lab7.* 和
tools/inject.py。不要把 Lab5 的可选 COW 分支、Lab6 的 Challenge 1 临时策略文件搬进来。
**输出要求**：直接修改文件；shell 脚本使用 LF 换行；保留课程原有的 lab2–lab7 注释。
[RELY]
lab7 已提供：
    kern/sync/{sem.c,wait.c,monitor.c,check_sync.c}；
    struct semaphore_t { int value; wait_queue_t wait_queue; }；
    struct condvar_t { semaphore_t sem; int count; monitor_t *owner; }；
    struct monitor_t { semaphore_t mutex, next; int next_count; condvar_t *cv; }；
    timer_t、add_timer()、del_timer()、run_timer_list()、do_sleep()；
    sched_class 的 init/enqueue/dequeue/pick_next/proc_tick 五个回调。
前序实验中可复用的接口：
    alloc_proc、do_fork、do_exit、do_wait、do_execve、proc_run、switch_to；
    pmm_init、alloc_pages、free_pages、mm_create、dup_mmap、do_pgfault；
    trapentry.S 的 SAVE_ALL/RESTORE_ALL、syscall() 分发。
[GUARANTEE]
必须保证下列接口在 lab7 中可链接、可运行：
    void schedule(void);
    int do_sleep(unsigned int time);
    void syscall(void);
    void trap(struct trapframe *tf);
    void check_sync(void);
    void cond_wait(condvar_t *cv);
    void cond_signal(condvar_t *cv);
不得修改上述公开接口名和参数列表；允许增加 static 辅助函数。
[SPECIFICATION]
## 前置整合
**Pre-Condition**：lab7 模板中前序实验函数体为空，但 sync/timer/sleep 框架完整；内核使用 Sv39，
单 hart，时钟中断由 clock_set_next_event() 驱动。
**Post-Condition**：Lab2–Lab6 能力恢复，且 Lab7 的睡眠和同步路径不被前序实现覆盖；内核能创建
check_sync 内核线程，哲学家线程可以通过 do_sleep 睡眠并被 run_timer_list 唤醒。
  **Case 1**：普通 fork 复制地址空间；Lab7 的 check_sync 只用 kernel_thread，不依赖用户态 fork。
  **Case 2**：时钟中断先 clock_set_next_event()、++ticks，再 run_timer_list()；不能调用
  lab3 的 print_ticks()，因为它在 DEBUG_GRADE 下会提前 panic。
  **Case 3**：mm_struct 用 semaphore_t mm_sem 互斥，不再使用 Lab6 的 lock_t mm_lock。
**Requirements**：保留 lab7 的 kern/sync、timer、mm_sem、SYS_sleep 和 test_lab7 注入脚本；
所有新增代码必须能被 riscv64-unknown-elf-gcc 以 -std=gnu99 -Wall 编译。
```

### 一-2 实现条件变量 `cond_wait` 与 `cond_signal`

```text
[PROMPT]
**任务**：修改 code/lab7/kern/sync/monitor.c 中 `//lab7 function1 YOUR CODE` 的位置，实现
Hoare 管程语义下的 cond_wait() 与 cond_signal()。
**操作要求**：必须在实际文件中修改，保留 monitor_init()/monitor_free() 的原有实现；把 YOUR CODE
替换为 2411061；不得改变 condvar_t/monitor_t 的字段；不得用忙等待代替睡眠。
**输出要求**：直接给出两个函数的完整实现，并说明 mutex、next、next_count、count 在每个阶段
的取值。
[RELY]
typedef struct condvar {
    semaphore_t sem;      // 等待者在此信号量上睡眠
    int count;            // 当前等待者数量
    monitor_t *owner;     // 所属管程
} condvar_t;

typedef struct monitor {
    semaphore_t mutex;    // 进入管程的互斥信号量，初值 1
    semaphore_t next;     // 因 signal 而让出管程的线程在此睡眠
    int next_count;       // 在 next 上睡眠的线程数
    condvar_t *cv;
} monitor_t;

可用接口：sem_init、down、up。
[GUARANTEE]
void cond_wait(condvar_t *cv);
void cond_signal(condvar_t *cv);
不改变函数签名；不新增全局变量。
[SPECIFICATION]
## cond_wait
**Pre-Condition**：调用线程已经通过 down(&mtp->mutex) 进入管程，cv->owner 指向该管程。
**Post-Condition**：调用线程在 cv->sem 上睡眠，醒来时重新持有管程；cv->count 在等待期间加一，
返回前减一。
  **Case 1（有信号者在 next 上等待）**：cv->count++；up(&owner->next)；down(&cv->sem)；
  cv->count--。
  **Case 2（没有信号者）**：cv->count++；up(&owner->mutex) 释放管程；down(&cv->sem)；
  cv->count--。
## cond_signal
**Pre-Condition**：调用线程持有管程；cv->owner 指向该管程。
**Post-Condition**：若 cv->count == 0，不做任何事；否则唤醒一个等待者，并让出管程直到该等待者
离开或再次等待。
  **Case 1（无等待者）**：count、next_count、mutex、next、cv->sem 都不改变。
  **Case 2（有等待者）**：next_count++；up(&cv->sem)；down(&owner->next)；next_count--。
**Requirements**：条件变量本身不提供互斥；不能在 cond_wait 中直接 schedule 而不经过信号量；
不能让 cond_signal 在唤醒后继续与等待者同时执行管程代码。
```

## 2411061-牛雨萱：模块二（管程版哲学家就餐）

### 二-1 用管程实现哲学家就餐

```text
[PROMPT]
**任务**：修改 code/lab7/kern/sync/check_sync.c 中 `//lab7 function2 YOUR CODE` 的位置，实现
phi_test_condvar()、phi_take_forks_condvar()、phi_put_forks_condvar() 三个函数。
**操作要求**：只能在管程 mutex 保护下读写 state_condvar[]；条件不满足时必须调用 cond_wait，
不能用 while 轮询；进餐结束后必须检查左右邻居；把 YOUR CODE 替换为 2411061。
**输出要求**：给出三个函数的完整实现，并说明为什么不会出现相邻两人同时 EATING，为什么不会死锁。
[RELY]
#define N 5
#define LEFT  (i - 1 + N) % N
#define RIGHT (i + 1) % N
#define THINKING 0
#define HUNGRY   1
#define EATING   2
extern int state_condvar[N];
extern monitor_t mt, *mtp;
extern condvar_t *cv;              // 实际通过 mtp->cv[i] 访问
可用接口：down(&mtp->mutex)、up(&mtp->mutex)、up(&mtp->next)、cond_wait(&mtp->cv[i])、
cond_signal(&mtp->cv[i])、mtp->next_count。
[GUARANTEE]
void phi_test_condvar(int i);
void phi_take_forks_condvar(int i);
void phi_put_forks_condvar(int i);
不改变函数签名；不新增共享全局状态；不删除信号量版的哲学家实现。
[SPECIFICATION]
## phi_test_condvar
**Pre-Condition**：调用者持有 mtp->mutex；state_condvar[] 可读写。
**Post-Condition**：仅当 i 为 HUNGRY 且左右邻居都不是 EATING 时，把 i 置为 EATING 并
cond_signal(&mtp->cv[i])；否则状态不变。
## phi_take_forks_condvar
**Pre-Condition**：哲学家 i 不在 EATING；管程已初始化。
**Post-Condition**：进入管程，把 i 置 HUNGRY；若测试后仍不能进餐，则在 cv[i] 上等待；
返回时 i 已处于 EATING，且调用者不再持有管程。
  **Case 1（无条件等待）**：phi_test_condvar 直接把 i 置 EATING，跳过 cond_wait。
  **Case 2（需要等待）**：cond_wait 释放管程并在 cv[i] 上睡眠；被 signal 唤醒后重新持有管程。
  **Case 3（离开管程）**：若 next_count > 0，up(&mtp->next)，否则 up(&mtp->mutex)。
## phi_put_forks_condvar
**Pre-Condition**：哲学家 i 正在 EATING，调用者不在管程内。
**Post-Condition**：进入管程，把 i 置 THINKING；分别测试 LEFT 和 RIGHT，唤醒满足条件的邻居；
按 next_count 决定唤醒 next 还是释放 mutex。
**Requirements**：所有 state_condvar[] 修改都在 mutex 内；不能在管程内 do_sleep；不能忙等；
必须同时检查左右邻居，避免两个相邻哲学家同时进餐。
```

### 二-2 内核同步基础设施理解题

```text
[PROMPT]
**任务**：阅读 kern/sync/{sem.c,wait.c,sched.c}，说明信号量、等待队列、线程阻塞/唤醒和调度之间的
关系。本题不要求修改代码，但回答必须结合真实接口。
[RELY]
void sem_init(semaphore_t *sem, int value);
void up(semaphore_t *sem);
void down(semaphore_t *sem);
bool try_down(semaphore_t *sem);
void wait_queue_init(wait_queue_t *queue);
void wait_current_set(wait_queue_t *queue, wait_t *wait, uint32_t wait_state);
void wakeup_wait(wait_queue_t *queue, wait_t *wait, uint32_t wakeup_flags, bool del);
void wakeup_first(wait_queue_t *queue, uint32_t wakeup_flags, bool del);
void schedule(void);
[GUARANTEE]
回答必须覆盖：semaphore_t 的 value 与 wait_queue 的作用；down 的阻塞路径；up 的唤醒路径；
被唤醒线程为什么要等 schedule 才运行；local_intr_save/restore 保护的临界区。
[SPECIFICATION]
**Pre-Condition**：线程 A 执行 down(&sem) 时 sem->value == 0；线程 B 随后执行 up(&sem)。
**Post-Condition**：A 从 PROC_RUNNING 变为 PROC_SLEEPING，进入 sem->wait_queue；B 把 A 从
等待队列摘下并置为 PROC_RUNNABLE；A 在后续调度中被 proc_run 选中后从 down 的 schedule 之后继续。
  **Case 1（资源可用）**：down 只做 value--，不阻塞。
  **Case 2（资源不可用）**：wait_current_set 把当前线程挂入队列，schedule 切走。
  **Case 3（up 时有等待者）**：wakeup_wait 唤醒队首，value 不增加；没有等待者时 value++。
**Requirements**：解释“唤醒”只是把线程放回就绪队列，不是立即运行；说明单核下关中断为什么能
保护信号量内部状态。
```

## 2411061-牛雨萱：模块三（同步基础设施与验证）

### 三-1 接通 `check_sync`、睡眠定时器与系统调用

```text
[PROMPT]
**任务**：在 code/lab7/kern/process/proc.c 中把 init_main 改为启动 check_sync 内核线程；确认
kern/trap/trap.c 的时钟中断调用 run_timer_list()；在 kern/syscall/syscall.c 中注册 SYS_sleep；
在 user/libs 中保留 sleep() 到 SYS_sleep 的封装。
**操作要求**：必须修改实际文件；保留 Lab6 的 SYS_gettime、SYS_lab6_set_priority；不要把
check_sync 放到用户态；不要把 run_timer_list 换成 print_ticks；保留 WT_TIMER 和 do_sleep。
**输出要求**：给出 init_main 的等待逻辑、时钟中断调用链和 sys_sleep 分发表项；说明为什么不直接
调用 schedule 而不设置定时器。
[RELY]
timer_t、timer_init()、add_timer()、del_timer()、run_timer_list()；
int do_sleep(unsigned int time)；
#define WT_TIMER (0x00000002 | WT_INTERRUPTED)；
static int (*syscalls[])(uint64_t arg[]) 的分发表；
SYS_sleep 已在 unistd.h 中定义。
[GUARANTEE]
static int init_main(void *arg);
void interrupt_handler(struct trapframe *tf);
static int sys_sleep(uint64_t arg[]);
不得改变 check_sync 的 void 返回值；不得删除 idleproc/initproc 的创建流程。
[SPECIFICATION]
## init_main 与 check_sync
**Pre-Condition**：proc_init 已创建 idleproc，initproc 即将运行 init_main。
**Post-Condition**：init_main 创建 check_sync 内核线程并 do_wait 它；check_sync 结束后 init_main
打印回收信息并停机。
  **Case 1**：kernel_thread(check_sync_main) 返回 pid > 0；init_main 循环 do_wait(0, NULL)。
  **Case 2**：创建失败时 panic，不能静默返回。
## 时钟与睡眠
**Pre-Condition**：do_sleep(time) 被调用，time > 0。
**Post-Condition**：当前线程置 PROC_SLEEPING、wait_state=WT_TIMER，timer 插入 timer_list；
schedule 切走；到期后 run_timer_list 调用 wakeup_proc，线程重新可运行。
  **Case 1（time == 0）**：立即返回 0，不睡眠。
  **Case 2（时钟中断）**：clock_set_next_event；++ticks；run_timer_list；不能调用 print_ticks。
  **Case 3（SYS_sleep）**：sys_sleep 从 arg[0] 取时间并调用 do_sleep。
**Requirements**：定时器必须在关中断下插入/删除；do_sleep 返回后要 del_timer，避免栈上的
timer_t 悬空；check_sync 的测试注入点必须保持在函数入口。
```

### 三-2 验证与评分路径

```text
[PROMPT]
**任务**：为 Lab7 建立可复现验证：用 tools/inject.py 把 test_lab7.c 注入临时副本，运行
tools/grade.sh，检查条件变量 50 分和哲学家管程 50 分；同时保留不注入测试的普通 QEMU 运行方式。
**操作要求**：不要修改 tools/grade.sh 的判定字符串；不要在源码中预先写入 test_lab7 标记，
否则 inject.py 会拒绝注入；报告要记录命令、预期输出和失败排查顺序。
**输出要求**：给出 make grade 的命令和关键输出行。
[RELY]
tools/inject.py 会在 check_sync() 入口插入：
    test_lab7_condvar();
    test_lab7_philosopher(phi_test_condvar, phi_take_forks_condvar, phi_put_forks_condvar);
tools/grade.sh 会 grep：
    [Test 1] Condition Variable: PASS
    [Test 2] Philosopher Monitor: PASS
[GUARANTEE]
只修改报告和验证脚本说明；不改变评分脚本的通过条件；不把测试代码永久放进 kern/sync。
[SPECIFICATION]
**Pre-Condition**：源码中不存在 test_lab7.h/test_lab7_condvar/test_lab7_philosopher 标记，
kern/test 目录不存在。
**Post-Condition**：inject.py 成功复制测试、把 kern/test 加入 Makefile、在 check_sync 入口注入
两个测试调用；make grade 输出两项 PASS，总分 100/100。
  **Case 1（条件变量失败）**：检查 cond_wait/cond_signal 的 count、next_count、mutex 取值。
  **Case 2（哲学家失败）**：检查 state_condvar[] 是否只在 mutex 内修改、是否同时测试左右邻居。
  **Case 3（超时/无输出）**：检查时钟中断是否调用 run_timer_list、do_sleep 是否入定时器。
**Requirements**：验证必须在临时副本中进行，不能污染提交的源码树。
```

## 2411061-牛雨萱：Challenge 1（死锁、重入与临界区重叠探测）

### 四-1 简化死锁/重入探测机制

```text
[PROMPT]
**任务**：在 code/lab7/kern/sync 下实现简化的同步探测机制，能够发现二值信号量的重入、
临界区重叠，以及“线程等待信号量、信号量持有者又在等待其他信号量”形成的等待图环路。
**操作要求**：必须修改真实文件；探测逻辑放在 probe.c/probe.h；只在 LAB7_CHALLENGE 宏下
接入 sem.c，默认 make grade 路径保持原行为；不得为了探测而修改课程评分字符串。
**输出要求**：给出等待图检测函数、重入/重叠判定函数和自测函数；检测到环路时打印
[lab7 probe] 信息并进入诊断快照状态，不直接 panic，避免影响自动评分。
[RELY]
semaphore_t 在 Challenge 下增加：
    int holder_pid;   // 当前二值信号量持有者
    int mutex_like;   // sem_init(value == 1) 时为 1
proc_struct 增加：
    void *wait_sem;   // 当前线程等待的信号量
可用接口：find_proc、proc_list、le2proc、local_intr_save/restore、cprintf。
[GUARANTEE]
int sync_probe_detect_cycle(int start_pid, semaphore_t *sem,
                            sync_probe_holder_fn holder_of,
                            sync_probe_wait_fn wait_of,
                            int max_pid);
void sync_probe_on_acquire(semaphore_t *sem);
void sync_probe_on_wait(semaphore_t *sem);
int sync_probe_self_test(void);
不改变 sem_init/down/up 的对外签名。
[SPECIFICATION]
**Pre-Condition**：存在二值信号量的持有者与等待者；current 和 proc_list 可用。
**Post-Condition**：发现环路时 deadlock_count 增加并打印等待链；发现重入/重叠时分别增加
reentry_count/overlap_count；自测打印
    [Challenge 1] Deadlock/Reentrancy Probe: PASS
  **Case 1**：pid 0 -> s0(holder=1) -> s1(holder=2) -> s2(holder=0) 应检测到环路。
  **Case 2**：等待链在无等待者的进程处结束，不应误报。
  **Case 3**：同一 pid 重复获取同一二值信号量应判定为重入；不同 pid 在 holder 未清零时获取
  应判定为临界区重叠。
**Requirements**：等待图最多追踪 16 层；用 visited[] 防止重复访问；检测打印不能递归触发
信号量操作；默认构建不启用探测接入。
```

## 2411061-牛雨萱：Challenge 2（简化 RCU）

### 五-1 单 hart 简化 RCU 与自测

```text
[PROMPT]
**任务**：在 code/lab7/kern/sync 下实现简化 RCU：读侧加锁/解锁、活跃读者检测、宽限期等待、
回调队列和发布/读取辅助宏；提供自测用例验证旧对象在宽限期结束前不会被释放。
**操作要求**：实现放在 rcu.c/rcu.h；用 LAB7_CHALLENGE 宏接入 check_sync 末尾；不得影响
make grade 的必做评分；回调执行时不能长时间关中断。
**输出要求**：给出 rcu_read_lock/rcu_read_unlock/synchronize_rcu/call_rcu/
rcu_process_callbacks/rcu_self_test，并说明宽限期和回调顺序。
[RELY]
proc_struct 增加：
    int rcu_read_depth;   // 读侧嵌套深度
可用接口：schedule、do_sleep、kernel_thread、do_wait、kmalloc、kfree、local_intr_save/restore。
[GUARANTEE]
void rcu_read_lock(void);
void rcu_read_unlock(void);
int rcu_readers_active(void);
void synchronize_rcu(void);
void call_rcu(rcu_head_t *head, rcu_callback_t func, void *arg);
int rcu_self_test(void);
不改变调度器和进程管理的公开接口。
[SPECIFICATION]
**Pre-Condition**：单 hart；读者在 rcu_read_lock/rcu_read_unlock 之间访问受保护指针。
**Post-Condition**：synchronize_rcu 在最后一个读者退出前不返回；旧对象只能在宽限期结束后
通过 call_rcu 回调释放；自测打印
    [Challenge 2] Simplified RCU: PASS
  **Case 1**：两个读者跨越 do_sleep 持有读锁，更新者 synchronize_rcu 必须等待两者退出。
  **Case 2**：读侧深度为 0 时 call_rcu 可以立即处理回调。
  **Case 3**：在读侧临界区内调用 synchronize_rcu 应 panic，防止自等待。
**Requirements**：rcu_process_callbacks 先关中断摘取 pending 链表，再在关中断外执行回调；
宽限期循环中调用 schedule，不能忙等占满 CPU。
```

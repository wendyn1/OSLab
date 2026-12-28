# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab 7：同步互斥 |
| **小组成员** | 2411061-牛雨萱、2410721-何熹淳、2414166-滕鑫 |
| **完成日期** | 2026-12-28 |
| **实验代码** | 仓库 `code/lab7/`，分支 `lab7` |

### 小组分工

| 成员 | 负责内容 | 交付内容 |
| --- | --- | --- |
| 2411061-牛雨萱 | 全部模块 | Lab2–Lab6 前置整合、`cond_wait()`/`cond_signal()`、管程版哲学家就餐、睡眠定时器接入、Challenge 1/2、报告与验证 |

***

## 一、实验目的

1. 理解同步与互斥的区别：同步描述事件发生的先后顺序，互斥描述共享资源在同一时刻只能被有限个执行流访问。
2. 理解临界区、进入区、退出区和剩余区，理解单核下“关中断”为什么可以作为最底层的互斥手段。
3. 理解等待队列 `wait_queue_t` 与等待项 `wait_t` 如何把“进程睡眠”和“事件发生”连接起来。
4. 理解信号量 `semaphore_t` 的 `value` 与 `down()`/`up()` 语义，能说明一次线程从阻塞到重新获得 CPU 的完整路径。
5. 在 ucore 中实现条件变量 `cond_wait()`/`cond_signal()`，理解 Hoare 管程的 `mutex`、`next`、`next_count` 与 `count` 的配合。
6. 使用管程和条件变量解决哲学家就餐问题，保证相邻哲学家不会同时进餐，并避免忙等待和死锁。
7. 完成 Challenge 1：实现简化的死锁/重入/临界区重叠探测机制。
8. 完成 Challenge 2：实现单 hart 简化 RCU 的读侧临界区、宽限期和回调机制，并提供自测用例。
9. 练习用四段式提示词（`[PROMPT]`/`[RELY]`/`[GUARANTEE]`/`[SPECIFICATION]`）驱动 AI 生成操作系统代码，并对生成结果做语义走查和测试。

***

## 二、实验环境

| 项目 | 本次实际环境 |
| --- | --- |
| 宿主环境 | Windows + 课程 WSL（`/mnt/e/OS/OSLab`） |
| 目标架构 | RISC-V 64，Sv39，QEMU `virt`，单 hart |
| 交叉编译器 | `riscv64-unknown-elf-gcc` |
| 模拟器 | `qemu-system-riscv64` + OpenSBI |
| 构建入口 | `code/lab7/Makefile` |
| 评分入口 | `code/lab7/tools/grade.sh`，由 `make grade` 调用 |
| 挑战入口 | `code/lab7/Makefile` 的 `make challenge` |
| 代码管理 | Git，分支 `lab7` |

**AI 工具使用情况：**

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 2411061-牛雨萱 | Codex | OpenAI Codex 桌面端模型 | 前置迁移、条件变量、哲学家就餐、Challenge 1/2、报告整合 |

***

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab7 的主线可以概括为：

```text
哲学家线程 -> 管程 -> 条件变量 -> 信号量 -> 等待队列 -> 进程睡眠/唤醒 -> 调度器
```

前序实验已经让内核具备进程调度、时钟中断、睡眠与唤醒、信号量等基础能力。Lab7 不再从零实现调度，而是把底层同步原语组合成更高层的 **管程（monitor）**：

1. **最底层是关中断**：`local_intr_save()`/`local_intr_restore()` 保证单核上对信号量内部状态、等待队列链表的修改不会被打断。
2. **第二层是等待队列**：`wait_queue_t` 把一个或多个 `wait_t` 组织成链表，`wait_current_set()` 把当前线程挂入队列并置为 `PROC_SLEEPING`，`wakeup_wait()` 把线程摘下并置为 `PROC_RUNNABLE`。
3. **第三层是信号量**：`semaphore_t` 用 `value` 记录可用资源数，`down()` 在资源不足时睡眠，`up()` 在有等待者时直接唤醒队首，没有等待者时才增加 `value`。
4. **第四层是条件变量与管程**：管程用 `mutex` 保证“同一时刻只有一个线程在管程内执行”；条件变量用 `cv->sem` 让线程在某个条件不成立时睡眠，并用 `next`/`next_count` 实现 Hoare 语义下的“信号者让出管程、等待者立即运行”。
5. **最上层是哲学家就餐**：`state_condvar[]` 是共享状态，`phi_take_forks_condvar()` 在管程内把状态改为 `HUNGRY`，条件不满足时 `cond_wait()`；`phi_put_forks_condvar()` 把状态改回 `THINKING` 并检查左右邻居是否可以被唤醒。

因此，本章的核心不是“写几个同步函数”，而是理解 **同步机制的分层**：关中断提供原子性，等待队列提供睡眠/唤醒，信号量提供计数资源，管程把互斥和条件等待封装成不容易出错的接口。

### 3.2 功能的逐步实现

1. **恢复前置能力**：把 Lab2 的物理页管理、Lab3 的 Trap、Lab4 的页表/进程、Lab5 的系统调用、Lab6 的调度框架迁入 `code/lab7`，同时保留 Lab7 新增的 `kern/sync`、`timer_t`、`mm_sem`、`do_sleep`、`SYS_sleep`。
2. **接通睡眠链路**：时钟中断不再调用 Lab3 的 `print_ticks()`，而是 `clock_set_next_event()` → `++ticks` → `run_timer_list()`；`do_sleep()` 把当前线程挂到定时器上并调用 `schedule()`。
3. **实现条件变量**：在 `monitor.c` 中实现 `cond_wait()`/`cond_signal()`，用 `mutex`、`next`、`next_count`、`count` 维护 Hoare 管程不变量。
4. **实现哲学家就餐**：在 `check_sync.c` 中实现三个 `*_condvar` 函数，保证状态修改都在管程内，条件不满足时睡眠而不是忙等。
5. **接入测试**：`init_main()` 启动 `check_sync` 内核线程；评分时 `tools/inject.py` 在 `check_sync()` 入口注入条件变量测试和哲学家压力测试。
6. **完成 Challenge**：在 `kern/sync/probe.c` 中实现等待图环路、重入和临界区重叠探测；在 `kern/sync/rcu.c` 中实现简化 RCU，并用 `make challenge` 运行自测。

***

## 四、实验内容与实现

### 前置工作：Lab2–Lab6 代码整合

| 文件（相对于 `code/lab7`） | 整合内容 |
| --- | --- |
| `kern/mm/default_pmm.c`、`pmm.c`、`kmalloc.c/h` | 恢复物理页分配/释放、页表分配与回收、SLOB 堆管理 |
| `kern/mm/vmm.c` | 恢复 VMA 管理、`dup_mmap()`、`exit_mmap()`；把 `mm_lock` 改为 Lab7 的 `mm_sem` |
| `kern/process/proc.c`、`switch.S` | 恢复 `alloc_proc()`、`do_fork()`、`do_exit()`、`do_wait()`、`do_execve()`、`proc_run()`、上下文切换；追加 Lab7 的 `do_sleep()` |
| `kern/trap/trap.c`、`trapentry.S` | 恢复 Trap 保存/恢复、系统调用分发；把时钟中断接到 `run_timer_list()` |
| `kern/syscall/syscall.c` | 恢复 Lab5 系统调用表，保留 `SYS_gettime`、`SYS_lab6_set_priority`，新增 `SYS_sleep` |
| `kern/schedule/sched.c`、`default_sched.c` | 恢复 `schedule()` 与 RR 调度类；保留 Lab7 的 `timer_list`、`add_timer()`、`del_timer()`、`run_timer_list()` |
| `user/libs/syscall.c`、`ulib.c` | 保留 Lab7 的变参 `syscall()`、`sys_sleep()` 和用户态 `sleep()` |

整合时特别注意三点：

- `kern/sync/sync.h` 在 Lab7 中已经删除了 `lock_t`，因此不能把 Lab6 的 `lock_init(&mm->mm_lock)` 原样搬入；`vmm.c` 必须使用 `sem_init(&mm->mm_sem, 1)`。
- Lab7 的 `sched.c` 已经提供 `timer_list` 和 `run_timer_list()`，只缺 `schedule()`；不能把 Lab6 的整个 `sched.c` 覆盖过来，否则会丢掉定时器逻辑。
- Lab7 的 `proc.h` 没有 Lab6 Challenge 1 的 `lab6_burst_estimate`/`lab6_quantum` 字段，迁移 `proc.c` 时不能引用这两个字段。

***

### 功能模块一：条件变量与管程

#### 4.1.1 数据结构

```c
typedef struct condvar {
    semaphore_t sem;        // 等待者在此信号量上睡眠
    int count;              // 当前等待者数量
    monitor_t *owner;       // 所属管程
} condvar_t;

typedef struct monitor {
    semaphore_t mutex;      // 进入管程的互斥信号量，初值 1
    semaphore_t next;       // 因 signal 而让出管程的线程在此睡眠
    int next_count;         // 在 next 上睡眠的线程数
    condvar_t *cv;          // 条件变量数组
} monitor_t;
```

| 字段 | 作用 |
| --- | --- |
| `mutex` | 保证任一时刻只有一个线程在管程内执行；进入管程 `down(&mutex)`，离开 `up(&mutex)` |
| `next` | 当线程执行 `cond_signal()` 唤醒别人时，自己需要让出管程，就在 `next` 上睡眠 |
| `next_count` | 记录有多少个“因 signal 而让出管程”的线程，等待者离开管程时用它决定唤醒谁 |
| `cv->count` | 记录当前有多少个线程等待在该条件变量上；`signal` 只在 `count > 0` 时才有动作 |

#### 4.1.2 `cond_wait()` 的实现

```c
void cond_wait(condvar_t *cv)
{
    cv->count++;
    if (cv->owner->next_count > 0) {
        up(&(cv->owner->next));
    } else {
        up(&(cv->owner->mutex));
    }
    down(&(cv->sem));
    cv->count--;
}
```

执行过程：

1. 调用者已经持有管程（`mutex.value == 0`）。
2. `cv->count++` 记录“我要在这个条件变量上等待”。
3. 如果已经有信号者在 `next` 上睡眠（`next_count > 0`），就 `up(next)` 把管程交给信号者；否则 `up(mutex)` 让其他线程可以进入管程。
4. `down(cv->sem)` 让当前线程睡眠，直到有人 `signal`。
5. 被唤醒后，当前线程重新持有管程，`cv->count--` 表示自己不再等待。

关键点：`cond_wait()` 返回时，调用者仍然持有管程。这是 Hoare 管程与“Mesa 管程”的重要区别：Hoare 语义下，被唤醒的等待者立即获得管程执行权，信号者转入 `next` 队列等待。

#### 4.1.3 `cond_signal()` 的实现

```c
void cond_signal(condvar_t *cv)
{
    if (cv->count > 0) {
        cv->owner->next_count++;
        up(&(cv->sem));
        down(&(cv->owner->next));
        cv->owner->next_count--;
    }
}
```

执行过程：

1. 如果 `cv->count == 0`，说明没有等待者，`signal` 是空操作；这一点与信号量不同，条件变量的信号不会“积累”。
2. 如果有等待者，`next_count++` 表示“我要让出管程并等待被唤醒”。
3. `up(cv->sem)` 唤醒一个等待者。
4. `down(next)` 让信号者睡眠，直到等待者离开管程或再次等待时 `up(next)`。
5. 信号者醒来后 `next_count--`，继续执行 `cond_signal()` 之后的代码。

#### 4.1.4 管程不变量

- `mutex.value + (next_count > 0 ? 1 : 0)` 表示管程的占用情况；正常情况下管程内最多一个执行流。
- `next_count` 只统计“因 signal 而阻塞”的线程；`cv->count` 只统计“在条件变量上等待”的线程。
- 等待者被唤醒时，`mutex.value == 0` 且 `next_count == 1`（由信号者占着 `next`），这与 `tools/test_lab7.c` 中 `test_cv_waiter` 的检查一致。
- `cond_signal()` 只能在持有管程时调用；`cond_wait()` 必须在持有管程时调用。

***

### 功能模块二：管程版哲学家就餐

#### 4.2.1 状态与资源

```c
#define N 5
#define LEFT  (i - 1 + N) % N
#define RIGHT (i + 1) % N
#define THINKING 0
#define HUNGRY   1
#define EATING   2

int state_condvar[N];
monitor_t mt, *mtp = &mt;
```

叉子不是独立变量，而是由“哲学家的状态”隐含表示：哲学家 `i` 的左右叉子分别对应 `state_condvar[LEFT]` 和 `state_condvar[RIGHT]` 是否处于 `EATING`。

#### 4.2.2 `phi_test_condvar()`

```c
void phi_test_condvar(int i)
{
    if (state_condvar[i] == HUNGRY &&
        state_condvar[LEFT] != EATING &&
        state_condvar[RIGHT] != EATING) {
        state_condvar[i] = EATING;
        cond_signal(&(mtp->cv[i]));
    }
}
```

该函数只负责“测试并推进状态”，不负责加锁；调用者必须已经持有 `mtp->mutex`。这样设计的好处是：

- `phi_take_forks_condvar()` 在进入管程后调用它；
- `phi_put_forks_condvar()` 在释放叉子后分别对左右邻居调用它；
- 测试代码可以在已经持有 `mt.mutex` 的情况下直接调用它，检查“条件不满足时状态不变”。

#### 4.2.3 `phi_take_forks_condvar()`

```c
void phi_take_forks_condvar(int i)
{
    down(&(mtp->mutex));
    state_condvar[i] = HUNGRY;
    phi_test_condvar(i);
    if (state_condvar[i] != EATING) {
        cond_wait(&(mtp->cv[i]));
    }
    if (mtp->next_count > 0) {
        up(&(mtp->next));
    } else {
        up(&(mtp->mutex));
    }
}
```

执行过程：

1. 进入管程，声明自己 `HUNGRY`。
2. 调用 `phi_test_condvar(i)`；如果左右邻居都不在进餐，自己立即变为 `EATING`。
3. 如果仍不是 `EATING`，说明至少有一把叉子被邻居占用，调用 `cond_wait(cv[i])` 睡眠；`cond_wait` 会释放管程并在被唤醒后重新持有管程。
4. 离开管程：如果 `next_count > 0`，说明有信号者在等待，`up(next)` 把管程交还给它；否则 `up(mutex)` 让其他线程进入。

#### 4.2.4 `phi_put_forks_condvar()`

```c
void phi_put_forks_condvar(int i)
{
    down(&(mtp->mutex));
    state_condvar[i] = THINKING;
    phi_test_condvar(LEFT);
    phi_test_condvar(RIGHT);
    if (mtp->next_count > 0) {
        up(&(mtp->next));
    } else {
        up(&(mtp->mutex));
    }
}
```

执行过程：

1. 进入管程，把自己从 `EATING` 改为 `THINKING`，相当于放下两把叉子。
2. 检查左邻居和右邻居：它们可能因为自己进餐而等待，现在条件可能满足。
3. 按 Hoare 管程规则离开：如果 `cond_signal` 唤醒了某个等待者，当前线程可能已经在 `next` 上睡眠；离开时要优先 `up(next)`。

#### 4.2.5 正确性分析

**互斥性：** 任何 `state_condvar[]` 的读写都在 `down(&mtp->mutex)` 与 `up(&mtp->mutex)`/`up(&mtp->next)` 之间完成；管程保证同一时刻只有一个线程在管程内。`phi_test_condvar()` 只有在左右邻居都不是 `EATING` 时才把 `i` 置为 `EATING`，因此不会出现相邻两人同时进餐。

**无死锁：** 哲学家不会“持有一把叉子再等另一把”。它要么在 `phi_test_condvar()` 中一次拿到两把叉子（状态直接变为 `EATING`），要么在 `cv[i]` 上等待，等待期间不持有任何叉子。资源请求是原子的，因此不会形成循环等待。

**无忙等：** 条件不满足时调用 `cond_wait()`，线程在信号量上睡眠，CPU 可以运行其他哲学家；没有 `while (state[...] == EATING);` 这样的自旋。

**无饥饿（在本实验规模下）：** 每次 `put` 都会检查左右邻居，条件满足就 `signal`；五个哲学家、四次进餐的有限负载下，等待者会被持续推进。

***

### 功能模块三：同步基础设施、睡眠与定时器

#### 4.3.1 信号量与等待队列

`semaphore_t` 的结构：

```c
typedef struct {
    int value;                 // 可用资源数；负值可表示等待者数量
    wait_queue_t wait_queue;   // 等待该信号量的线程队列
} semaphore_t;
```

`down()` 的路径：

1. `local_intr_save()` 关中断，保护 `sem->value` 和等待队列。
2. 若 `sem->value > 0`，执行 `value--`，恢复中断并返回；线程不阻塞。
3. 否则构造栈上的 `wait_t`，调用 `wait_current_set(&sem->wait_queue, wait, WT_KSEM)`，把当前线程置为 `PROC_SLEEPING` 并挂入队列。
4. 恢复中断，调用 `schedule()` 切走。
5. 被 `up()` 唤醒后，从 `schedule()` 返回，重新关中断，`wait_current_del()` 把自己从队列删除，恢复中断并返回。

`up()` 的路径：

1. 关中断。
2. 若等待队列为空，`sem->value++`，恢复中断返回。
3. 否则取队首 `wait`，调用 `wakeup_wait(&sem->wait_queue, wait, WT_KSEM, 1)`，把对应线程置为 `PROC_RUNNABLE` 并加入就绪队列；`value` 不增加。

回答问题：

- **`semaphore_t` 的作用**：把“资源计数”和“等待队列”绑定在一起，`value` 表示可用资源数，`wait_queue` 表示因为资源不足而睡眠的线程。
- **`wait_queue_t` 的作用**：把等待同一事件的线程组织成链表，支持 `wakeup_first`、`wakeup_wait` 等操作。
- **`down()` 为什么可能阻塞**：资源计数为 0 时，当前线程不能继续，必须睡眠等待其他线程 `up()`。
- **`up()` 为什么可能唤醒线程**：释放资源时如果有等待者，直接把资源“转交”给等待者比 `value++` 更高效，避免刚加一又被别人抢走。
- **被唤醒的线程为什么还需要调度**：`wakeup_wait()` 只是把线程状态改为 `PROC_RUNNABLE` 并放入就绪队列；它不会立即切换 CPU。只有调度器下一次选中它，`proc_run()` 恢复其上下文后，它才从 `schedule()` 之后继续执行。

#### 4.3.2 `do_sleep()` 与定时器

```c
int do_sleep(unsigned int time)
{
    if (time == 0) return 0;
    bool intr_flag;
    local_intr_save(intr_flag);
    timer_t __timer, *timer = timer_init(&__timer, current, time);
    current->state = PROC_SLEEPING;
    current->wait_state = WT_TIMER;
    add_timer(timer);
    local_intr_restore(intr_flag);

    schedule();

    del_timer(timer);
    return 0;
}
```

`timer_t` 挂在全局 `timer_list` 上，`add_timer()` 按到期时间有序插入，`del_timer()` 从链表删除并修正后继节点的相对到期时间。时钟中断到来时：

```c
clock_set_next_event();
++ticks;
run_timer_list();
```

`run_timer_list()` 递减队首定时器的 `expires`，到期后调用 `wakeup_proc(proc)` 把睡眠线程放回就绪队列，最后调用 `sched_class_proc_tick(current)` 推进当前线程的时间片。

这里不能沿用 Lab3 的 `print_ticks()`：它在 `DEBUG_GRADE` 下会执行 `panic("EOT: kernel seems OK.")`，而哲学家测试需要运行多个睡眠周期，提前 panic 会让评分脚本拿不到测试输出。

#### 4.3.3 `check_sync` 与 `init_main`

`init_main()` 不直接运行用户程序，而是创建 `check_sync` 内核线程并等待它：

```c
extern void check_sync(void);

static int check_sync_main(void *arg)
{
    check_sync();
    return 0;
}

static int init_main(void *arg)
{
    int pid = kernel_thread(check_sync_main, NULL, 0);
    if (pid <= 0) panic("init_main: create check_sync failed: %d", pid);
    while (do_wait(0, NULL) == 0) { }
    cprintf("all user-mode processes have quit.\n");
    cprintf("init check memory pass.\n");
    panic("init: all user processes have exited");
}
```

`check_sync()` 内部先运行信号量版哲学家，再初始化管程并运行条件变量版哲学家。评分时 `tools/inject.py` 会在 `check_sync()` 的入口插入：

```c
test_lab7_condvar();
test_lab7_philosopher(phi_test_condvar, phi_take_forks_condvar, phi_put_forks_condvar);
```

这样测试代码只存在于临时评分副本中，不会污染提交的源码树。

#### 4.3.4 `SYS_sleep` 系统调用

`kern/syscall/syscall.c` 在分发表中增加：

```c
static int sys_sleep(uint64_t arg[]) {
    unsigned int time = (unsigned int)arg[0];
    return do_sleep(time);
}

[SYS_sleep] = sys_sleep,
```

用户态 `user/libs/syscall.c` 通过变参 `syscall()` 把 `SYS_sleep` 和时间参数放进寄存器，`user/libs/ulib.c` 的 `sleep()` 再封装成用户可调用的接口。

***

### 功能模块四：Challenge 1——死锁、重入与临界区重叠探测

#### 4.4.1 设计目标

Challenge 1 要求在多进程/线程运行同步互斥问题时，动态判断是否出现死锁的必要条件，以及是否出现多个进程同时进入临界区的情况；发现后打印探测信息并进入同步监控状态。

实现位于 `kern/sync/probe.c`、`probe.h`，并通过 `LAB7_CHALLENGE` 宏接入 `sem.c`：

- `semaphore_t` 增加 `holder_pid`（二值信号量当前持有者）和 `mutex_like`（是否按互斥量使用）。
- `struct proc_struct` 增加 `wait_sem`，记录线程当前等待的信号量。
- 成功 `down` 一个二值信号量时，`sync_probe_on_acquire()` 检查重入/重叠并记录持有者。
- 即将睡眠在信号量上时，`sync_probe_on_wait()` 沿着“等待者 → 信号量持有者 → 持有者等待的信号量”构造等待图。

#### 4.4.2 等待图环路检测

```c
int sync_probe_detect_cycle(int start_pid, semaphore_t *sem,
                            sync_probe_holder_fn holder_of,
                            sync_probe_wait_fn wait_of,
                            int max_pid);
```

检测过程：

1. 从 `start_pid` 等待的 `sem` 出发，取 `holder = sem->holder_pid`。
2. 若 `holder == start_pid`，说明等待图形成环，返回 1。
3. 否则查找 `holder` 对应的进程，取它正在等待的信号量，继续向下走。
4. 用 `visited[]` 防止重复访问，最多追踪 16 层；找不到持有者或链结束则返回 0。

真实路径使用 `find_proc()` 和 `proc->wait_sem`；自测路径使用函数指针传入数组，避免为了测试真的制造死锁。

#### 4.4.3 重入与临界区重叠

`sync_probe_observe_acquire(sem, pid, verbose)` 检查：

- `sem->holder_pid == pid`：同一线程重复获取同一个二值信号量，判定为重入。
- `sem->holder_pid != 0 && != pid`：上一个持有者尚未释放就出现新持有者，判定为临界区重叠。

检测到后分别增加 `reentry_count`、`overlap_count`，并打印 `[lab7 probe]` 信息。

#### 4.4.4 自测

`sync_probe_self_test()` 用局部信号量构造三种情况：

1. `pid 0 -> s0(holder=1) -> s1(holder=2) -> s2(holder=0)`，应检测到三节点环路。
2. 链在 `pid 1` 处结束，不应误报环路。
3. 同一 pid 重复获取、不同 pid 在 holder 未清零时获取，应分别判定为重入和重叠。

通过时打印：

```text
[Challenge 1] Deadlock/Reentrancy Probe: PASS
```

***

### 功能模块五：Challenge 2——简化 RCU

#### 4.5.1 设计目标

Challenge 2 要求参考 Linux RCU，实现简化的 RCU 同步机制并提供测试用例。实现位于 `kern/sync/rcu.c`、`rcu.h`，采用单 hart 简化模型：

- `rcu_read_lock()`/`rcu_read_unlock()`：增加/减少当前进程的 `rcu_read_depth`。
- `rcu_readers_active()`：扫描 `proc_list`，只要存在 `rcu_read_depth > 0` 的进程，就说明宽限期未结束。
- `synchronize_rcu()`：在当前线程不在读侧临界区的前提下，循环 `schedule()` 直到没有活跃读者，然后处理回调。
- `call_rcu(head, func, arg)`：把回调挂到 `rcu_pending` 链表；没有活跃读者时立即处理，否则由后续 `synchronize_rcu()`/`rcu_process_callbacks()` 处理。
- `rcu_assign_pointer()`/`rcu_dereference()`：用编译器内存屏障约束发布和读取顺序。

#### 4.5.2 宽限期与回调

```c
void synchronize_rcu(void)
{
    if (current != NULL && current->rcu_read_depth > 0) {
        panic("synchronize_rcu called from an RCU read-side section");
    }
    while (rcu_readers_active()) {
        schedule();
    }
    rcu_process_callbacks();
}
```

`rcu_process_callbacks()` 在关中断下摘取 `rcu_pending` 链表，再在关中断外依次执行回调，避免回调里的 `kfree()` 长时间关中断。

#### 4.5.3 自测用例

`rcu_self_test()`：

1. 分配 `old->value = 1`，发布到 `rcu_test_ptr`。
2. 创建两个读者线程；读者在 `rcu_read_lock()` 内读取指针并 `do_sleep(3)`，模拟读侧临界区跨越调度。
3. 更新者 `do_sleep(2)` 后把指针替换为 `new->value = 2`，调用 `synchronize_rcu()` 等待两个读者都离开读侧。
4. 宽限期结束后 `call_rcu()` 释放旧对象，检查 `rcu_seen_old > 0`、`rcu_seen_new > 0`、`rcu_old_freed == 1`、两个读者都结束。

通过时打印：

```text
[Challenge 2] Simplified RCU: PASS
```

Challenge 代码通过 `#ifdef LAB7_CHALLENGE` 接入，不影响默认 `make grade` 的必做评分路径；运行 `make challenge` 会以 `-DLAB7_CHALLENGE` 重新编译并启动 QEMU。

***

### 练习的 spec 与 prompt 说明

完整的四段式提示词见 `report/prompt.md`。每个模块的写法遵循相同结构：

| 部分 | 写法 | 作用 |
| --- | --- | --- |
| `[PROMPT]` | 说明任务、必须修改的真实文件、必须保留的既有代码、输出形式 | 让 AI 知道“做什么”和“不能动什么” |
| `[RELY]` | 粘贴真实的 `condvar_t`/`monitor_t`/`semaphore_t` 字段和可用函数签名 | 防止 AI 凭记忆改写结构体或调用不存在的接口 |
| `[GUARANTEE]` | 列出必须保持不变的函数签名和公开接口 | 保证生成代码能接入课程框架 |
| `[SPECIFICATION]` | 写前置条件、后置条件、成功/失败/边界 Case | 让 AI 生成可验证的行为，而不是只生成“看起来像”的代码 |

本实验各模块的 spec 重点分别是：

1. **条件变量模块**：明确 `count` 在等待期间加一、返回前减一；明确 `next_count > 0` 时 `cond_wait` 要 `up(next)` 而不是 `up(mutex)`；明确 `cond_signal` 在 `count == 0` 时必须是空操作。
2. **哲学家模块**：明确 `state_condvar[]` 的读写必须在 `mtp->mutex` 内；明确 `phi_test_condvar` 只测试和推进状态、不负责加锁；明确 `put` 要同时检查左右邻居。
3. **睡眠/验证模块**：明确 `do_sleep` 先入定时器再 `schedule`，返回后 `del_timer`；明确时钟中断调用 `run_timer_list`；明确测试注入只能在临时副本中进行。
4. **Challenge 1**：明确等待图链条的起点、持有者、终点和最大深度；明确重入与临界区重叠的判定条件。
5. **Challenge 2**：明确读侧嵌套计数、宽限期判定、回调链表和 `synchronize_rcu` 不得在读侧调用。

***

### 调试过程中出现的问题与解决

| 问题 | 现象 | 原因 | 解决 |
| --- | --- | --- | --- |
| 直接照搬 Lab6 `sched.c` | `timer_list`、`do_sleep` 相关符号丢失 | Lab7 的 `sched.c` 在 Lab6 基础上增加了定时器逻辑，整文件覆盖会丢代码 | 只把 `schedule()` 插入 Lab7 的 `sched.c`，保留 `add_timer`/`del_timer`/`run_timer_list` |
| 照搬 Lab6 `vmm.c` | `mm_lock` 未定义 | Lab7 删除了 `lock_t`，改用 `semaphore_t mm_sem` | 把 `lock_init(&mm->mm_lock)` 改为 `sem_init(&mm->mm_sem, 1)` |
| 时钟中断仍调用 `print_ticks()` | `DEBUG_GRADE` 下提前 `panic` | `print_ticks()` 在第 100 个 tick 主动结束内核 | 时钟中断改为 `run_timer_list()`，不调用 `print_ticks()` |
| `cond_wait` 先 `down(cv->sem)` 再释放 `mutex` | 等待者睡着时仍占着管程，其他线程无法进入，系统卡死 | 释放管程和睡眠的顺序反了 | 先 `up(next)`/`up(mutex)`，再 `down(cv->sem)` |
| `cond_signal` 只 `up(cv->sem)` 不 `down(next)` | 信号者和被唤醒者同时执行管程代码，`mutex.value` 不变量被破坏 | 缺少 Hoare 语义的“信号者让出管程” | `next_count++` → `up(cv->sem)` → `down(next)` → `next_count--` |
| `phi_test_condvar` 在 `put` 中只检查一个邻居 | 压力测试偶尔出现相邻同时 `EATING` | 释放叉子后只唤醒了左边或右边 | `phi_put_forks_condvar` 同时调用 `phi_test_condvar(LEFT)` 和 `phi_test_condvar(RIGHT)` |
| `check_sync` 未被调用 | QEMU 没有任何测试输出 | `init_main` 仍按 Lab6 启动 `user_main` | `init_main` 改为创建 `check_sync_main` 内核线程并 `do_wait` |
| Challenge 1 自测误报 FAIL | `[Challenge 1] ... FAIL` | 自测用 `pid 0` 作为起点，而检测函数先判断 `holder <= 0`，导致环回到 0 时提前返回 | 先判断 `holder == start_pid`，并把自测改成 1→2→3→1 的正 pid 环 |
| Challenge 宏未启用时引用新增字段 | 默认构建缺少 `holder_pid`/`wait_sem` | 挑战字段放在 `#ifdef` 内 | 把诊断字段改为无条件字段，只有探测逻辑用 `#ifdef LAB7_CHALLENGE` 控制 |
| RCU 回调在中断关闭时执行 | 可能长时间关中断 | `rcu_process_callbacks` 先摘链表再执行回调 | 回调在 `local_intr_restore` 之后执行 |

***

## 五、测试与验证

### 5.1 必做部分：`make grade`

2411061 在课程 WSL 中执行：

```bash
cd /mnt/e/OS/OSLab/code/lab7
make grade
```

实际输出关键行：

```text
lab7 injection complete
Building Lab7 tests...
...
Running Lab7 tests...
  - condition variable: PASS (50/50)
  - philosopher monitor: PASS (50/50)
Total Score: 100/100
```

![图 1 清理后重新执行 make grade](evidence/lab7/lab7_grade_clean_start.png)

图 1：在 `code/lab7` 中先执行 `make clean`，再执行 `make grade`；评分脚本重新注入测试并开始构建。

![图 2 make grade 100/100](evidence/lab7/lab7_grade_100.png)

图 2：`make grade` 最终输出 `condition variable: PASS (50/50)`、`philosopher monitor: PASS (50/50)` 和 `Total Score: 100/100`。

完整记录见 `report/evidence/lab7/grade-100.log`。

编译过程中出现的 warning：

| warning | 说明 |
| --- | --- |
| `check_sync.c:116/188` 的 `(int)arg` | 课程模板用 `void *` 传递哲学家编号，rv64 下指针和 int 宽度不同；不影响运行 |
| `check_sync.c:216/231` 的 `(void *)i` | 同上，把整数编号转成线程参数 |
| `test_lab7.c:260` 的 `(void *)i` | 测试代码同样的编号传递方式 |
| `testbss.c:29` 数组越界 | 课程测试程序**故意**越界访问 BSS，用于验证缺页/BSS 处理，不是 Lab7 错误 |

### 5.2 必做部分：普通 QEMU 运行

```bash
make clean
make
timeout 40 qemu-system-riscv64 -machine virt -nographic -bios default \
  -device loader,file=bin/ucore.img,addr=0x80200000 \
  | tee /tmp/lab7-qemu.log
```

预期看到信号量版和条件变量版哲学家的 `thinking/eating/quit` 输出，最后打印：

```text
all user-mode processes have quit.
init check memory pass.
```

### 5.3 Challenge 验证

```bash
make challenge
# 等价于 sh tools/challenge.sh
```

该目标会：

1. `make clean`；
2. 用 `DEFS+=-DLAB7_CHALLENGE` 重新构建；
3. 启动 QEMU 60 秒，并由 `tools/challenge.sh` grep 两行 Challenge PASS。

预期输出：

```text
[Challenge 1] Deadlock/Reentrancy Probe: PASS
[Challenge 2] Simplified RCU: PASS
[lab7 probe] checks=... deadlock=0 reentry=... overlap=...
  - Challenge 1 deadlock/reentrancy probe: PASS (1/2)
  - Challenge 2 simplified RCU: PASS (1/2)
Total Challenge Score: 2/2
```

![图 3 make challenge 2/2](evidence/lab7/lab7_challenge_2of2.png)

图 3：`make challenge` 最终输出 Challenge 1 的 `deadlock/reentrancy probe: PASS`、Challenge 2 的 `simplified RCU: PASS`，总分 `Total Challenge Score: 2/2`。

`make challenge` 不影响 `make grade` 的判分字符串；如果只做必做部分，仍然使用 `make grade`。

### 5.4 `make grade` 是否足够证明实验完成？

- 对**两个必做练习**（条件变量、管程版哲学家就餐），`make grade` 是课程提供的官方评分入口，`Total Score: 100/100` 已经证明这两项通过。
- 但 `make grade` 只 grep 两个 PASS 字符串，**不包含 Challenge 1/2**；要证明挑战内容，需要额外运行 `make challenge` 并看到两行 Challenge PASS。
- 另外，`make grade` 使用 `DEBUG_GRADE` 构建，不代替普通 `make qemu` 的启动/哲学家输出检查。建议提交前至少保留：
  1. `make grade` 的 100/100 输出；
  2. `make challenge` 的 Challenge PASS 输出；
  3. 普通 `make qemu` 的 `all user-mode processes have quit.` / `init check memory pass.` 输出。

***

## 六、实验总结与收获

### 6.1 本实验知识点与 OS 原理的对应

| 实验知识点 | 对应 OS 原理知识点 | 联系与差异 |
| --- | --- | --- |
| `local_intr_save/restore` | 关中断实现临界区 | 实验中单核关中断即可互斥；多核还需要自旋锁、原子指令和内存屏障 |
| `wait_queue_t`/`wait_t` | 等待队列与睡眠唤醒 | 实验用双向链表；真实内核还会区分可中断/不可中断睡眠、超时和优先级 |
| `semaphore_t` 的 `value` | 计数信号量 | 实验的 `down/up` 用关中断保护；真实系统可能用 futex、乐观自旋或等待队列组合 |
| `condvar_t` 的 `count`/`sem` | 条件变量 | 实验实现 Hoare 语义；POSIX 条件变量通常是 Mesa 语义，signal 后不立即切换 |
| `monitor_t` 的 `mutex`/`next` | 管程与信号者优先 | 实验用 `next` 显式实现 Hoare 交接；Java `synchronized` 更接近 Mesa |
| 哲学家就餐 | 经典同步/死锁问题 | 实验用管程把“拿两把叉子”变成原子操作；真实系统还要考虑公平性和活锁 |
| `do_sleep`/`run_timer_list` | 定时器与睡眠队列 | 实验用相对到期时间的链表；真实系统常用时间轮、红黑树或最小堆 |
| `SYS_sleep` | 系统调用与用户态封装 | 实验用寄存器传参；真实系统还要处理信号中断睡眠、时钟精度和权限 |
| Challenge 1 等待图 | 死锁检测/资源分配图 | 实验追踪二值信号量的持有者和等待关系；真实系统需要处理多资源、多实例和检测开销 |
| Challenge 2 RCU | 读多写少同步 | 实验用单 hart 读侧嵌套计数和宽限期；真实 RCU 需要 per-CPU 计数、静默态、回调批处理和内存屏障 |

### 6.2 OS 原理中很重要、但本实验没有对应上的知识点

1. **多核同步**：自旋锁、原子操作、内存屏障、每 CPU 变量、RCU、跨核 IPI。
2. **可中断睡眠与信号**：`wait_event_interruptible`、`ERESTARTSYS`、超时睡眠、优先级继承。
3. **Mesa 与 Hoare 的工程差异**：POSIX 条件变量通常要求在 `while` 循环中检查条件，而本实验的 Hoare 管程可以在 `if` 后直接继续。
4. **完整死锁检测与恢复**：资源分配图、银行家算法、死锁检测器；本实验只做简化等待图探测，不实现资源抢占/回滚。
5. **完整 RCU**：per-CPU 读侧计数、静默态、宽限期加速、回调线程、内存屏障和 `kfree_rcu`。
6. **优先级反转与实时调度**：优先级继承、优先级天花板、EDF/RM。
7. **无锁数据结构**：CAS、ABA 问题、hazard pointer、RCU 保护的数据结构。

### 6.3 AI 协作开发的经验

1. **先把结构体贴进 `[RELY]`**：条件变量和管程的字段很多，AI 很容易凭记忆写出 `cv->owner->mutex` 之外的错误字段；把真实定义贴进去后，生成代码的字段名基本一次正确。
2. **把“不能动什么”写进 `[PROMPT]`**：例如“不要覆盖 Lab7 的 timer 逻辑”“不要把 `mm_lock` 搬进来”“测试注入只能在临时副本”，这些约束比“请实现条件变量”更能避免返工。
3. **用 `[SPECIFICATION]` 写边界**：`cond_signal` 在 `count == 0` 时必须是空操作、`cond_wait` 返回时必须重新持有管程、`do_sleep(0)` 必须立即返回，这些边界是测试最容易抓到的点。
4. **先生成最小实现，再用测试反推**：`tools/test_lab7.c` 的检查非常具体（`mutex.value`、`next_count`、`cv.count`），先让代码通过语义走查，再逐项对照测试，比一次性写大段代码更可靠。
5. **Challenge 与必做路径隔离**：Challenge 1/2 用 `#ifdef LAB7_CHALLENGE` 隔离，默认 `make grade` 仍走原来的必做路径；挑战自测由 `make challenge` 单独构建，避免挑战代码的编译问题影响必做评分。

### 6.4 总结

Lab7 让我们把“关中断—等待队列—信号量—条件变量—管程”这条分层链路真正串了起来。条件变量不是“带计数的信号量”：它的 `signal` 不会积累，等待者必须在管程互斥保护下检查条件；Hoare 管程的 `next`/`next_count` 则解决了“信号者让出管程、等待者立即运行”的交接问题。哲学家就餐的管程版把“拿两把叉子”做成一个原子状态转换，从根本上避免了“持有一把叉子等另一把”的循环等待，也避免了忙等。Challenge 1 进一步把等待关系抽象为等待图，Challenge 2 用读侧嵌套计数和宽限期展示了 RCU 的基本思想。通过本实验，我们对同步原语的语义、边界和工程取舍有了更具体的理解。

***

## 附录：主要修改文件

| 文件 | 修改内容 |
| --- | --- |
| `kern/sync/monitor.c` | 实现 `cond_wait()`、`cond_signal()` |
| `kern/sync/check_sync.c` | 实现三个 `*_condvar` 函数；Challenge 自测入口 |
| `kern/sync/probe.c`、`probe.h` | Challenge 1：等待图环路、重入、临界区重叠探测 |
| `kern/sync/rcu.c`、`rcu.h` | Challenge 2：简化 RCU、宽限期、回调与自测 |
| `kern/sync/sem.c`、`sem.h` | 信号量字段与 Challenge 1 探测接入 |
| `kern/process/proc.c`、`proc.h` | 迁入 Lab4–Lab6 进程管理；`do_sleep()`；`wait_sem`/`rcu_read_depth` |
| `kern/schedule/sched.c` | 补全 `schedule()`，保留 Lab7 定时器逻辑 |
| `kern/trap/trap.c` | 时钟中断接入 `run_timer_list()` |
| `kern/syscall/syscall.c` | 增加 `SYS_sleep` 分发表项 |
| `kern/mm/vmm.c` | 使用 `mm_sem` 替代 `mm_lock` |
| `kern/mm/pmm.c`、`default_pmm.c`、`kmalloc.c` | 恢复 Lab2 物理内存管理 |
| `kern/trap/trapentry.S`、`kern/process/switch.S` | 恢复 Trap 与上下文切换 |
| `kern/schedule/default_sched.c`、`default_sched_stride.c` | 恢复 RR/Stride 调度类 |
| `Makefile` | 增加 `make challenge` 目标 |
| `report/prompt.md` | 四段式提示词与规格记录 |
| `report/report.md` | 本报告 |

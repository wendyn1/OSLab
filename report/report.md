# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
|------|------|
| **实验名称** | Lab 7：同步互斥 |
| **小组成员** | 2411061-牛雨萱、2410721-何熹淳、2414166-滕鑫 |
| **完成日期** | 2026-12-28 |

### 小组分工

练习如何分工？

| 成员 | 负责的练习/模块 |
|------|----------------|
| 2411061-牛雨萱 | 全部练习与模块：Lab2–Lab6 前置整合、条件变量、管程版哲学家就餐、同步基础设施与睡眠定时器、Challenge 1、Challenge 2 |

实验报告如何分工？

| 成员 | 负责的报告部分 |
|------|----------------|
| 2411061-牛雨萱 | 全部章节：实验目的、实验环境、整体逻辑、各模块实现与提示词、测试验证、总结与收获 |

---

## 一、实验目的

本实验的主要目的是：

1. 理解同步与互斥的区别，理解临界区、进入区、退出区和剩余区，理解单核下关中断为什么可以作为最底层的互斥手段。
2. 理解等待队列 `wait_queue_t`、等待项 `wait_t` 与信号量 `semaphore_t` 的关系，能够说明线程从阻塞到重新获得 CPU 的完整路径。
3. 在 ucore 中实现条件变量 `cond_wait()`/`cond_signal()`，理解 Hoare 管程的 `mutex`、`next`、`next_count` 与 `count` 的配合。
4. 使用管程和条件变量解决哲学家就餐问题，保证相邻哲学家不会同时进餐，并避免忙等待和死锁。
5. 完成 Challenge 1：实现简化的死锁、重入和临界区重叠探测机制。
6. 完成 Challenge 2：实现单 hart 简化 RCU 的读侧临界区、宽限期和回调机制，并提供自测用例。
7. 学习使用 AI 辅助开发操作系统核心功能，并通过 `make grade`、`make challenge` 和 QEMU 运行结果验证实现。

---

## 二、实验环境

你们使用的 AI 工具：

| 成员 | AI 编程工具 | 底层模型 | 备注 |
|------|------------|---------|------|
| 2411061-牛雨萱 | Codex | OpenAI Codex 桌面端模型 | 前置迁移、条件变量、哲学家就餐、Challenge 1/2、报告整合 |

**说明：**

- **AI 编程工具**：Codex 桌面端。
- **底层模型**：OpenAI Codex 桌面端模型。

其他实验环境：

| 项目 | 本次实际环境 |
| --- | --- |
| 宿主环境 | Windows + 课程 WSL（`/mnt/e/OS/OSLab`） |
| 目标架构 | RISC-V 64，Sv39，QEMU `virt`，单 hart |
| 交叉编译器 | `riscv64-unknown-elf-gcc` |
| 模拟器 | `qemu-system-riscv64` + OpenSBI |
| 构建入口 | `code/lab7/Makefile` |
| 评分入口 | `code/lab7/tools/grade.sh`，由 `make grade` 调用 |
| 挑战入口 | `code/lab7/tools/challenge.sh`，由 `make challenge` 调用 |

---

## 三、实验整体逻辑分析

### 2.1 本章节的逻辑主线

Lab7 的主线可以概括为：

```text
哲学家线程 -> 管程 -> 条件变量 -> 信号量 -> 等待队列 -> 进程睡眠/唤醒 -> 调度器
```

前序实验已经让内核具备进程调度、时钟中断、睡眠与唤醒、信号量等基础能力。Lab7 不再从零实现调度，而是把底层同步原语组合成更高层的**管程（monitor）**：

1. **最底层是关中断**：`local_intr_save()`/`local_intr_restore()` 保证单核上对信号量内部状态、等待队列链表的修改不会被打断。
2. **第二层是等待队列**：`wait_queue_t` 把一个或多个 `wait_t` 组织成链表，`wait_current_set()` 把当前线程挂入队列并置为 `PROC_SLEEPING`，`wakeup_wait()` 把线程摘下并置为 `PROC_RUNNABLE`。
3. **第三层是信号量**：`semaphore_t` 用 `value` 记录可用资源数，`down()` 在资源不足时睡眠，`up()` 在有等待者时直接唤醒队首，没有等待者时才增加 `value`。
4. **第四层是条件变量与管程**：管程用 `mutex` 保证“同一时刻只有一个线程在管程内执行”；条件变量用 `cv->sem` 让线程在某个条件不成立时睡眠，并用 `next`/`next_count` 实现 Hoare 语义下的“信号者让出管程、等待者立即运行”。
5. **最上层是哲学家就餐**：`state_condvar[]` 是共享状态，`phi_take_forks_condvar()` 在管程内把状态改为 `HUNGRY`，条件不满足时 `cond_wait()`；`phi_put_forks_condvar()` 把状态改回 `THINKING` 并检查左右邻居是否可以被唤醒。

本章的核心不是“写几个同步函数”，而是理解**同步机制的分层**：关中断提供原子性，等待队列提供睡眠/唤醒，信号量提供计数资源，管程把互斥和条件等待封装成不容易出错的接口。

### 2.2 功能的逐步实现

1. **首先恢复前置能力**：把 Lab2 的物理页管理、Lab3 的 Trap、Lab4 的页表/进程、Lab5 的系统调用、Lab6 的调度框架迁入 `code/lab7`，同时保留 Lab7 新增的 `kern/sync`、`timer_t`、`mm_sem`、`do_sleep`、`SYS_sleep`。
2. **接着接通睡眠链路**：时钟中断不再调用 Lab3 的 `print_ticks()`，而是 `clock_set_next_event()` → `++ticks` → `run_timer_list()`；`do_sleep()` 把当前线程挂到定时器上并调用 `schedule()`。
3. **然后实现条件变量**：在 `monitor.c` 中实现 `cond_wait()`/`cond_signal()`，用 `mutex`、`next`、`next_count`、`count` 维护 Hoare 管程不变量。
4. **随后实现哲学家就餐**：在 `check_sync.c` 中实现三个 `*_condvar` 函数，保证状态修改都在管程内，条件不满足时睡眠而不是忙等。
5. **最后完成 Challenge**：在 `kern/sync/probe.c` 中实现等待图环路、重入和临界区重叠探测；在 `kern/sync/rcu.c` 中实现简化 RCU，并用 `make challenge` 运行自测。

这个顺序的原因是：没有前序能力和定时器，哲学家线程无法睡眠和醒来；没有信号量/等待队列，条件变量无法实现阻塞；没有正确的条件变量语义，哲学家就餐只能靠忙等或侥幸运行。

---

## 四、实验内容与实现

### 功能模块一：条件变量与管程

**负责人：** 2411061-牛雨萱

#### 模块功能描述

**需要实现/修改的函数：**

```c
void cond_wait(condvar_t *cv);
void cond_signal(condvar_t *cv);
void monitor_init(monitor_t *mtp, size_t num_cv);   // 框架提供
void monitor_free(monitor_t *mtp, size_t num_cv);   // 框架提供
```

**功能说明：**

该模块在已经实现的管程和内核信号量基础上提供条件变量同步机制，使多个内核线程能够围绕某个共享条件进行等待和通知。`cond_wait` 用于当前线程暂时无法继续执行时进入条件变量等待状态，并在被唤醒后重新获得管程的互斥访问权；`cond_signal` 用于通知等待在指定条件变量上的线程，使其中一个等待线程获得继续执行的机会。

核心数据结构：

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

实现代码：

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

#### 最终提示词

````markdown
[PROMPT]
**任务**：修改 code/lab7/kern/sync/monitor.c 中 //lab7 function1 的位置，实现 Hoare 管程语义下的
cond_wait() 与 cond_signal()。
**操作要求**：必须在实际文件中修改，保留 monitor_init()/monitor_free() 的原有实现；把 YOUR CODE
替换为 2411061；不得改变 condvar_t/monitor_t 的字段；不得用忙等待代替睡眠。
**输出要求**：直接给出两个函数的完整实现，并说明 mutex、next、next_count、count 在每个阶段
的取值。
[RELY]
typedef struct condvar { semaphore_t sem; int count; monitor_t *owner; } condvar_t;
typedef struct monitor { semaphore_t mutex; semaphore_t next; int next_count; condvar_t *cv; } monitor_t;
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
  **Case 1（有信号者在 next 上等待）**：cv->count++；up(&owner->next)；down(&cv->sem)；cv->count--。
  **Case 2（没有信号者）**：cv->count++；up(&owner->mutex) 释放管程；down(&cv->sem)；cv->count--。
## cond_signal
**Pre-Condition**：调用线程持有管程；cv->owner 指向该管程。
**Post-Condition**：若 cv->count == 0，不做任何事；否则唤醒一个等待者，并让出管程直到该等待者
离开或再次等待。
  **Case 1（无等待者）**：count、next_count、mutex、next、cv->sem 都不改变。
  **Case 2（有等待者）**：next_count++；up(&cv->sem)；down(&owner->next)；next_count--。
````

#### 实现迭代过程

本模块的实现经历了 2 次迭代，过程如下：

##### 第一次迭代

**遇到的问题：**

- 问题 1：最初把 `cond_wait` 写成先 `down(cv->sem)` 再释放 `mutex`，导致等待者已经睡眠但仍占着管程，其他线程无法进入，系统卡死。
- 问题 2：`cond_signal` 只执行 `up(cv->sem)`，没有执行 `down(next)`，信号者和被唤醒者可能同时执行管程代码。

**问题解决策略：**

- 针对问题 1：在 `[SPECIFICATION]` 中明确“先释放管程，再在条件变量上睡眠”，把顺序调整为 `up(next)/up(mutex)` → `down(cv->sem)`。
- 针对问题 2：补充 Hoare 语义要求：`next_count++` → `up(cv->sem)` → `down(next)` → `next_count--`。

##### 第二次迭代

**最终结果：**

经过 2 次迭代，该模块最终：

- ✅ 编译通过
- ✅ 条件变量测试通过（50/50）
- ✅ 功能符合预期

**关键改进点总结：**

1. 在 `[RELY]` 中完整列出 `condvar_t`/`monitor_t` 字段，避免 AI 凭记忆改写结构体。
2. 在 `[SPECIFICATION]` 中明确 `cond_wait` 返回时必须重新持有管程。
3. 在 `[SPECIFICATION]` 中明确 `cond_signal` 对空条件变量必须是空操作。

---

### 功能模块二：管程版哲学家就餐

**负责人：** 2411061-牛雨萱

#### 模块功能描述

**需要实现/修改的函数：**

```c
void phi_test_condvar(int i);
void phi_take_forks_condvar(int i);
void phi_put_forks_condvar(int i);
```

**功能说明：**

该模块使用管程和条件变量实现经典的哲学家就餐问题。系统中共有 5 个哲学家线程，每个哲学家在“思考、等待用餐、进餐”几个状态之间不断转换。哲学家只有在左右两把叉子均未被相邻哲学家占用时才能进入进餐状态；当哲学家完成进餐后，应释放自己占用的资源，并使可能已经具备用餐条件的相邻哲学家获得继续执行的机会。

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

#### 最终提示词

````markdown
[PROMPT]
**任务**：修改 code/lab7/kern/sync/check_sync.c 中 //lab7 function2 的位置，实现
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
**Post-Condition**：进入管程，把 i 置 HUNGRY；若测试后仍不能进餐，则在 cv[i] 上等待；返回时
i 已处于 EATING，且调用者不再持有管程。
## phi_put_forks_condvar
**Pre-Condition**：哲学家 i 正在 EATING，调用者不在管程内。
**Post-Condition**：进入管程，把 i 置 THINKING；分别测试 LEFT 和 RIGHT，唤醒满足条件的邻居；
按 next_count 决定唤醒 next 还是释放 mutex。
````

#### 实现迭代过程

本模块的实现经历了 2 次迭代，过程如下：

##### 第一次迭代

**遇到的问题：**

- 问题 1：`phi_put_forks_condvar` 只检查了一个邻居，压力测试偶尔出现相邻哲学家同时 `EATING`。
- 问题 2：`phi_test_condvar` 试图自己加锁，导致在已经持有 `mtp->mutex` 时重复进入管程。

**问题解决策略：**

- 针对问题 1：在 `[SPECIFICATION]` 中明确 `put` 必须分别调用 `phi_test_condvar(LEFT)` 和 `phi_test_condvar(RIGHT)`。
- 针对问题 2：在 `[RELY]` 中说明 `phi_test_condvar` 只测试和推进状态，不负责加锁，锁由 `take`/`put` 负责。

##### 第二次迭代

**最终结果：**

经过 2 次迭代，该模块最终：

- ✅ 编译通过
- ✅ 哲学家管程测试通过（50/50）
- ✅ 压力测试中不存在相邻同时 `EATING`

**关键改进点总结：**

1. 在 `[SPECIFICATION]` 中明确所有 `state_condvar[]` 修改都必须在 `mtp->mutex` 内。
2. 在 `[SPECIFICATION]` 中明确 `put` 要同时检查左右邻居。
3. 在 `[GUARANTEE]` 中要求保留信号量版哲学家实现，便于对照两种同步方式。

---

### 功能模块三：内核同步基础设施（理解题）

**负责人：** 2411061-牛雨萱

本题不要求修改实验框架代码，重点说明信号量、等待队列、线程唤醒和调度之间的关系。

#### 1. `semaphore_t` 在其中承担什么作用？

`semaphore_t` 把“资源计数”和“等待队列”绑定在一起：

```c
typedef struct {
    int value;                 // 可用资源数
    wait_queue_t wait_queue;   // 等待该资源的线程队列
} semaphore_t;
```

- `value > 0` 表示还有可用资源，`down()` 可以直接把 `value--` 后返回；
- `value == 0` 表示资源已经用完，新的 `down()` 必须让线程睡眠；
- `wait_queue` 保存因为该信号量资源不足而阻塞的线程；
- `sem_init(sem, value)` 负责设置初始资源数并初始化等待队列；
- `try_down(sem)` 是非阻塞版本：`value > 0` 时减一并返回 `true`，否则立即返回 `false`，不会把线程挂入等待队列。

因此，`semaphore_t` 是“资源状态 + 等待者集合”的统一描述。

#### 2. `wait_queue_t` 在其中承担什么作用？

`wait_queue_t` 是等待同一事件的线程队列：

```c
typedef struct {
    list_entry_t wait_head;
} wait_queue_t;
```

每个等待项 `wait_t` 关联一个 `proc_struct`、唤醒标志和所属等待队列。相关接口的作用：

| 接口 | 作用 |
| --- | --- |
| `wait_queue_init(queue)` | 初始化等待队列头，使队列为空 |
| `wait_current_set(queue, wait)` | 把当前线程的 `wait_t` 挂入队列，并把当前线程置为 `PROC_SLEEPING` |
| `wait_current_del(queue, wait)` | 线程被唤醒后把自己从队列中删除 |
| `wakeup_wait(wait, flags)` | 唤醒指定 `wait_t` 关联的线程，把它从等待队列摘下并置为 `PROC_RUNNABLE` |
| `wakeup_first(queue)` | 唤醒等待队列中的第一个线程 |

`wait_queue_t` 本身不保存资源数量，它只负责“谁在等这个事件”；资源计数由 `semaphore_t.value` 保存。

#### 3. `down()` 为什么可能导致线程阻塞？

`down()` 最终调用 `__down()`。简化后的关键路径是：

```c
local_intr_save(intr_flag);
if (sem->value > 0) {
    sem->value--;
    local_intr_restore(intr_flag);
    return 0;
}
wait_current_set(&sem->wait_queue, wait, WT_KSEM);
local_intr_restore(intr_flag);
schedule();
local_intr_save(intr_flag);
wait_current_del(&sem->wait_queue, wait);
local_intr_restore(intr_flag);
```

线程 A 执行 `down(&sem)` 时，如果 `sem->value == 0`，说明当前没有可用资源。A 不能继续执行，否则会破坏互斥/资源计数，因此：

1. 构造一个 `wait_t`；
2. 调用 `wait_current_set()` 把 A 挂到 `sem->wait_queue`；
3. 把 A 的状态从 `PROC_RUNNING` 改为 `PROC_SLEEPING`；
4. 调用 `schedule()` 主动让出 CPU。

所以 `down()` 的阻塞不是“循环等待”，而是把当前线程放入等待队列并睡眠。

#### 4. `up()` 为什么可能导致等待线程被唤醒？

`up()` 最终调用 `__up()`：

```c
local_intr_save(intr_flag);
wait_t *wait = wait_queue_first(&sem->wait_queue);
if (wait == NULL) {
    sem->value++;
} else {
    wakeup_wait(wait, WT_KSEM);
}
local_intr_restore(intr_flag);
```

线程 B 执行 `up(&sem)` 时：

- 如果等待队列为空，说明没有线程在等，直接把 `sem->value++`；
- 如果等待队列不为空，说明有线程因为资源不足而睡眠，此时不需要先 `value++` 再让别人抢，而是直接把资源“转交”给队首等待者：
  - `wakeup_wait()` 把该等待项从队列中删除；
  - 把对应线程的状态改为 `PROC_RUNNABLE`；
  - 把该线程加入就绪队列。

因此 `up()` 可能唤醒等待线程，是因为它发现等待队列非空，并执行了“唤醒队首 + 资源转交”。

#### 5. 被唤醒的线程为什么还需要经过调度才能继续运行？

`wakeup_wait()`/`wakeup_proc()` 只做两件事：

1. 把线程状态从 `PROC_SLEEPING` 改为 `PROC_RUNNABLE`；
2. 把线程加入就绪队列。

它**不会**立即切换 CPU，也不会直接执行被唤醒线程的代码。真正的运行还需要：

```text
schedule()
  -> sched_class_pick_next()
  -> sched_class_dequeue(next)
  -> proc_run(next)
  -> switch_to(&prev->context, &next->context)
```

只有调度器选中该线程并完成上下文切换后，线程才会从 `down()` 中的 `schedule()` 之后继续执行，然后执行 `wait_current_del()` 并返回。

#### 一次完整的阻塞到恢复过程

| 阶段 | 线程 A | 线程 B | 调度器/等待队列 |
| --- | --- | --- | --- |
| 1 | 执行 `down(&sem)`，发现 `value == 0` | — | — |
| 2 | `wait_current_set()` 把 A 挂入 `sem->wait_queue` | — | A 变为 `PROC_SLEEPING` |
| 3 | A 调用 `schedule()` 让出 CPU | — | 调度器选择其他线程 |
| 4 | — | 执行 `up(&sem)` | 发现等待队列非空 |
| 5 | — | `wakeup_wait()` 唤醒 A | A 变 `PROC_RUNNABLE`，加入就绪队列 |
| 6 | — | B 继续执行 | 调度器之后选中 A |
| 7 | A 从 `schedule()` 返回，`wait_current_del()` 删除等待项 | — | `down()` 返回，A 继续执行 |

结论：`semaphore_t` 负责资源计数，`wait_queue_t` 负责组织等待者，`down()` 负责阻塞，`up()` 负责唤醒，`schedule()` 负责真正把 CPU 交给被唤醒线程。五者缺一不可。

---

### 运行支撑：睡眠定时器与 `check_sync` 接入（非手册独立模块）

> 说明：操作手册的 Lab7 只列出“功能模块一：条件变量”“功能模块二：管程版哲学家就餐”和“功能模块三：内核同步基础设施（理解题）”，没有单独的“功能模块四”。本节不是新增课程模块，而是为了让 Lab7 测试能够运行所做的前置整合与运行支撑：`check_sync` 需要创建哲学家内核线程，哲学家需要 `do_sleep()` 睡眠，`do_sleep()` 又依赖 `run_timer_list()` 和 `init_main()` 的启动/回收流程。

**负责人：** 2411061-牛雨萱

#### 运行支撑说明

**需要实现/修改的函数：**

```c
int do_sleep(unsigned int time);
void interrupt_handler(struct trapframe *tf);
static int sys_sleep(uint64_t arg[]);
static int init_main(void *arg);
```

**功能说明：**

`down()` 在资源不足时把当前线程挂入 `sem->wait_queue` 并调用 `schedule()`；`up()` 在有等待者时直接唤醒队首，没有等待者时才增加 `value`。`do_sleep()` 把当前线程置为 `PROC_SLEEPING`、设置 `WT_TIMER`，并把 `timer_t` 插入全局 `timer_list`；时钟中断调用 `run_timer_list()` 递减到期时间并唤醒睡眠线程。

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

#### 支撑实现提示词

````markdown
[PROMPT]
**任务**：在 code/lab7 中接通 check_sync、do_sleep、run_timer_list 和 SYS_sleep；把 init_main 改为
启动 check_sync 内核线程；确认时钟中断调用 run_timer_list 而不是 print_ticks。
**操作要求**：必须修改实际文件；保留 Lab6 的 SYS_gettime、SYS_lab6_set_priority；不要把
check_sync 放到用户态；不要把 run_timer_list 换成 print_ticks；保留 WT_TIMER 和 do_sleep。
**输出要求**：给出 init_main 的等待逻辑、时钟中断调用链和 sys_sleep 分发表项；说明为什么不直接
调用 schedule 而不设置定时器。
[RELY]
timer_t、timer_init()、add_timer()、del_timer()、run_timer_list()；
int do_sleep(unsigned int time)；
#define WT_TIMER (0x00000002 | WT_INTERRUPTED)；
static int (*syscalls[])(uint64_t arg[]) 的分发表；SYS_sleep 已在 unistd.h 中定义。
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
## 时钟与睡眠
**Pre-Condition**：do_sleep(time) 被调用，time > 0。
**Post-Condition**：当前线程置 PROC_SLEEPING、wait_state=WT_TIMER，timer 插入 timer_list；
schedule 切走；到期后 run_timer_list 调用 wakeup_proc，线程重新可运行。
  **Case 1（time == 0）**：立即返回 0，不睡眠。
  **Case 2（时钟中断）**：clock_set_next_event；++ticks；run_timer_list；不能调用 print_ticks。
  **Case 3（SYS_sleep）**：sys_sleep 从 arg[0] 取时间并调用 do_sleep。
````

#### 实现迭代过程

这部分运行支撑的实现经历了 2 次迭代，过程如下：

##### 第一次迭代

**遇到的问题：**

- 问题 1：迁移 Lab6 的 `sched.c` 时把 Lab7 的 `timer_list`、`add_timer`、`del_timer`、`run_timer_list` 覆盖掉了。
- 问题 2：迁移 Lab6 的 `vmm.c` 时仍使用 `mm_lock`，但 Lab7 已删除 `lock_t`，编译失败。
- 问题 3：时钟中断仍调用 Lab3 的 `print_ticks()`，在 `DEBUG_GRADE` 下第 100 个 tick 提前 `panic`。

**问题解决策略：**

- 针对问题 1：只把 `schedule()` 插入 Lab7 的 `sched.c`，保留定时器逻辑。
- 针对问题 2：把 `lock_init(&mm->mm_lock)` 改为 `sem_init(&mm->mm_sem, 1)`。
- 针对问题 3：时钟中断改为 `run_timer_list()`，不调用 `print_ticks()`。

##### 第二次迭代

**最终结果：**

经过 2 次迭代，这部分运行支撑最终：

- ✅ 编译通过
- ✅ `make grade` 100/100
- ✅ 哲学家线程可以正常睡眠和唤醒

**关键改进点总结：**

1. 在 `[PROMPT]` 中明确“不能覆盖 Lab7 的定时器逻辑”。
2. 在 `[SPECIFICATION]` 中明确 `do_sleep(0)` 必须立即返回。
3. 在 `[SPECIFICATION]` 中明确时钟中断必须调用 `run_timer_list()`。

---

### Challenge 1：简化死锁、重入与临界区重叠探测

**负责人：** 2411061-牛雨萱

**需要实现/修改的函数：**

```c
int sync_probe_detect_cycle(int start_pid, semaphore_t *sem,
                            sync_probe_holder_fn holder_of,
                            sync_probe_wait_fn wait_of,
                            int max_pid);
int sync_probe_observe_acquire(semaphore_t *sem, int pid, int verbose);
void sync_probe_on_acquire(semaphore_t *sem);
void sync_probe_on_wait(semaphore_t *sem);
int sync_probe_self_test(void);
```

**功能说明：**

`semaphore_t` 增加 `holder_pid` 和 `mutex_like`，`proc_struct` 增加 `wait_sem`。成功获取二值信号量时检查重入/临界区重叠；即将睡眠时沿“等待者 → 信号量持有者 → 持有者等待的信号量”追踪等待图，若回到起点则判定死锁环路并打印 `[lab7 probe]` 诊断信息。

```c
int sync_probe_detect_cycle(int start_pid, semaphore_t *sem,
                            sync_probe_holder_fn holder_of,
                            sync_probe_wait_fn wait_of,
                            int max_pid)
{
    semaphore_t *visited[PROBE_MAX_CHAIN];
    int depth = 0;
    while (depth < PROBE_MAX_CHAIN) {
        int holder = holder_of(sem);
        if (holder == start_pid) return 1;
        if (holder <= 0 || holder >= max_pid) return 0;
        for (int i = 0; i < depth; i++) {
            if (visited[i] == sem) return 0;
        }
        visited[depth++] = sem;
        sem = wait_of(holder);
        if (sem == NULL) return 0;
    }
    return 0;
}
```

#### 最终提示词

````markdown
[PROMPT]
**任务**：在 code/lab7/kern/sync 下实现简化的同步探测机制，能够发现二值信号量的重入、
临界区重叠，以及“线程等待信号量、信号量持有者又在等待其他信号量”形成的等待图环路。
**操作要求**：必须修改真实文件；探测逻辑放在 probe.c/probe.h；只在 LAB7_CHALLENGE 宏下
接入 sem.c，默认 make grade 路径保持原行为；不得为了探测而修改课程评分字符串。
**输出要求**：给出等待图检测函数、重入/重叠判定函数和自测函数；检测到环路时打印
[lab7 probe] 信息并进入诊断快照状态，不直接 panic，避免影响自动评分。
[RELY]
semaphore_t 增加 holder_pid、mutex_like；proc_struct 增加 wait_sem。
可用接口：find_proc、proc_list、le2proc、local_intr_save/restore、cprintf。
[GUARANTEE]
int sync_probe_detect_cycle(...);
void sync_probe_on_acquire(semaphore_t *sem);
void sync_probe_on_wait(semaphore_t *sem);
int sync_probe_self_test(void);
不改变 sem_init/down/up 的对外签名。
[SPECIFICATION]
**Pre-Condition**：存在二值信号量的持有者与等待者；current 和 proc_list 可用。
**Post-Condition**：发现环路时 deadlock_count 增加并打印等待链；发现重入/重叠时分别增加
reentry_count/overlap_count；自测打印 [Challenge 1] Deadlock/Reentrancy Probe: PASS。
  **Case 1**：pid 1 -> s0(holder=2) -> s1(holder=3) -> s2(holder=1) 应检测到环路。
  **Case 2**：等待链在无等待者的进程处结束，不应误报。
  **Case 3**：同一 pid 重复获取同一二值信号量应判定为重入；不同 pid 在 holder 未清零时获取
  应判定为临界区重叠。
````

#### 实现迭代过程

本模块的实现经历了 2 次迭代，过程如下：

##### 第一次迭代

**遇到的问题：**

- Challenge 1 自测输出 `FAIL`。原因是自测用 `pid 0` 作为起点，而检测函数先执行
  `if (holder <= 0) return 0;`，环回到 `pid 0` 时被提前当作“无持有者”返回。

**问题解决策略：**

- 在 `[SPECIFICATION]` 中明确“先判断 `holder == start_pid`，再判断 holder 是否有效”；
- 把自测改成正 pid 环：`pid 1 -> holder 2 -> holder 3 -> holder 1`。

##### 第二次迭代

**最终结果：**

经过 2 次迭代，该模块最终：

- ✅ 编译通过
- ✅ Challenge 1 自测 PASS
- ✅ 环路、重入、临界区重叠三类情况均能被检测

**关键改进点总结：**

1. 检测顺序必须先判断是否回到起点，再判断 holder 是否合法。
2. 自测使用正 pid，避免把 `holder == 0` 与“环回到 pid 0”混淆。
3. 探测代码只在 `LAB7_CHALLENGE` 下接入，不影响默认 `make grade`。

---

### Challenge 2：简化 RCU

**负责人：** 2411061-牛雨萱

**需要实现/修改的函数：**

```c
void rcu_read_lock(void);
void rcu_read_unlock(void);
int rcu_readers_active(void);
void synchronize_rcu(void);
void call_rcu(rcu_head_t *head, rcu_callback_t func, void *arg);
void rcu_process_callbacks(void);
int rcu_self_test(void);
```

**功能说明：**

采用单 hart 简化模型：`rcu_read_lock()`/`rcu_read_unlock()` 增加/减少当前进程的 `rcu_read_depth`；`rcu_readers_active()` 扫描 `proc_list` 判断宽限期是否结束；`synchronize_rcu()` 在没有活跃读者前循环 `schedule()`；`call_rcu()` 把回调挂到 `rcu_pending` 链表，在宽限期结束后执行。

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

#### 最终提示词

````markdown
[PROMPT]
**任务**：在 code/lab7/kern/sync 下实现简化 RCU：读侧加锁/解锁、活跃读者检测、宽限期等待、
回调队列和发布/读取辅助宏；提供自测用例验证旧对象在宽限期结束前不会被释放。
**操作要求**：实现放在 rcu.c/rcu.h；用 LAB7_CHALLENGE 宏接入 check_sync 末尾；不得影响
make grade 的必做评分；回调执行时不能长时间关中断。
**输出要求**：给出 rcu_read_lock/rcu_read_unlock/synchronize_rcu/call_rcu/
rcu_process_callbacks/rcu_self_test，并说明宽限期和回调顺序。
[RELY]
proc_struct 增加 rcu_read_depth；可用接口：schedule、do_sleep、kernel_thread、do_wait、
kmalloc、kfree、local_intr_save/restore。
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
通过 call_rcu 回调释放；自测打印 [Challenge 2] Simplified RCU: PASS。
  **Case 1**：两个读者跨越 do_sleep 持有读锁，更新者 synchronize_rcu 必须等待两者退出。
  **Case 2**：读侧深度为 0 时 call_rcu 可以立即处理回调。
  **Case 3**：在读侧临界区内调用 synchronize_rcu 应 panic，防止自等待。
````

#### 实现迭代过程

本模块的实现经历了 2 次迭代，过程如下：

##### 第一次迭代

**遇到的问题：**

- `rcu_process_callbacks()` 最初在关中断状态下直接执行回调，回调里的 `kfree()` 可能让关中断时间过长。
- 自测需要证明“旧对象在宽限期结束前不会被释放”，但只检查指针值无法判断释放时机。

**问题解决策略：**

- 在 `[SPECIFICATION]` 中明确：先关中断摘取 `rcu_pending` 链表，再在关中断外执行回调。
- 在自测中增加 `rcu_old_freed` 标志，由 `call_rcu` 回调设置；只有两个读者都结束后才允许置位。

##### 第二次迭代

**最终结果：**

经过 2 次迭代，该模块最终：

- ✅ 编译通过
- ✅ Challenge 2 自测 PASS
- ✅ 两个读者都退出后旧对象才被释放

**关键改进点总结：**

1. 回调执行放在关中断之外，避免长时间关中断。
2. 用 `rcu_read_depth` 记录读侧嵌套，支持读侧临界区跨越 `do_sleep`。
3. 用 `rcu_old_freed` 标志验证释放时机，而不是只看指针是否变化。

---

## 五、测试与验证

### 5.1 `make` 构建

在 `code/lab7` 中执行：

```bash
make clean
make
```

编译过程截图：

![make 编译过程](evidence/lab7/lab7_make_build.png)

图 1：`make` 重新编译内核与用户程序，`kern/sync/probe.c`、`kern/sync/rcu.c` 等文件均参与构建。

链接和镜像生成截图：

![make 链接与 objcopy](evidence/lab7/lab7_make_objcopy.png)

图 2：`ld bin/kernel` 成功后执行 `riscv64-unknown-elf-objcopy ... bin/ucore.img`，生成 QEMU 启动镜像。

### 5.2 `make grade` 必做评分

```bash
make grade
```

关键输出：

```text
lab7 injection complete
Building Lab7 tests...
Running Lab7 tests...
  - condition variable: PASS (50/50)
  - philosopher monitor: PASS (50/50)
Total Score: 100/100
```

![make grade 100/100](evidence/lab7/lab7_grade_100.png)

图 3：`make grade` 输出 `condition variable: PASS (50/50)`、`philosopher monitor: PASS (50/50)` 和 `Total Score: 100/100`。

### 5.3 `make challenge` 挑战验证

```bash
make challenge
# 等价于 sh tools/challenge.sh
```

关键输出：

```text
Running Lab7 challenge tests...
  - Challenge 1 deadlock/reentrancy probe: PASS (1/2)
  - Challenge 2 simplified RCU: PASS (1/2)
Total Challenge Score: 2/2
```

![make challenge 2/2](evidence/lab7/lab7_challenge_2of2.png)

图 4：`make challenge` 两项 Challenge 均 PASS，总分 `Total Challenge Score: 2/2`。

#### Challenge 测试用例

| 内容 | 位置 |
| --- | --- |
| Challenge 1 测试用例 | `kern/sync/probe.c` 的 `sync_probe_self_test()` |
| Challenge 2 测试用例 | `kern/sync/rcu.c` 的 `rcu_self_test()` |
| Challenge 测试入口 | `kern/sync/check_sync.c` 末尾 `#ifdef LAB7_CHALLENGE` 代码块 |
| Challenge 自动运行脚本 | `tools/challenge.sh`，由 `make challenge` 调用 |
| Challenge 终端截图 | `report/evidence/lab7/lab7_challenge_2of2.png` |
| Challenge 原始 QEMU 输出 | 运行后生成 `code/lab7/.challenge.out`，可用 `grep Challenge code/lab7/.challenge.out` 查看 |

`sync_probe_self_test()` 包含三个 Case：

1. `pid 1 -> s0(holder=2) -> s1(holder=3) -> s2(holder=1)`，应检测到等待图环路；
2. 等待链在无等待者的进程处结束，不应误报；
3. 同一 pid 重复获取应判定为重入，不同 pid 在 holder 未清零时获取应判定为临界区重叠。

`rcu_self_test()` 的 Case：

1. 两个读者在 `rcu_read_lock()` 内 `do_sleep(3)`，更新者调用 `synchronize_rcu()` 必须等两个读者都退出；
2. 宽限期结束后 `call_rcu()` 执行回调释放旧对象；
3. 检查 `rcu_seen_old > 0`、`rcu_seen_new > 0`、`rcu_old_freed == 1`、两个读者都结束。

运行 `make challenge` 后，QEMU 串口原始输出保存在 `code/lab7/.challenge.out`，其中应包含：

```text
[Challenge 1] Deadlock/Reentrancy Probe: PASS
[Challenge 2] Simplified RCU: PASS
```

### 5.4 普通 QEMU 运行

模板要求提供“编译及运行成功”的输出。`make` 截图证明编译成功；下面这次普通 QEMU 运行（不是 `make grade` 的 DEBUG_GRADE 路径）证明内核能启动、运行两版哲学家并完成回收：

```bash
make clean
make
timeout 40 qemu-system-riscv64 -machine virt -nographic -bios default \
  -device loader,file=bin/ucore.img,addr=0x80200000 \
  | tee /tmp/lab7-qemu.log
```

`timeout` 到期返回 124 是正常现象，表示 QEMU 已被主动结束。预期看到信号量版和条件变量版哲学家的 `thinking/eating/quit` 输出，最后打印：

```text
all user-mode processes have quit.
init check memory pass.
```

![普通 QEMU 运行结束](evidence/lab7/lab7_qemu_run.png)

图 5：普通 QEMU 运行中，信号量版和条件变量版哲学家都完成 4 轮进餐并 `quit`，随后输出 `all user-mode processes have quit.` 和 `init check memory pass.`。

最后的：

```text
kernel panic at kern/process/proc.c:680:
    init: all user processes have exited
```

是 `init_main()` 在所有进程回收完成后主动 `panic` 停机，属于实验收尾逻辑，不是运行失败。完整串口日志见 `report/evidence/lab7/qemu-run.log`。

### 5.5 编译 warning 说明

| warning | 说明 |
| --- | --- |
| `check_sync.c` 的 `(int)arg` / `(void *)i` | 课程模板用 `void *` 传递哲学家编号，rv64 下指针和 int 宽度不同，只是 warning，不影响运行 |
| `test_lab7.c` 的 `(void *)i` | 测试代码同样的编号传递方式 |
| `testbss.c` 数组越界 | 课程测试程序故意越界访问 BSS，用于验证缺页/BSS 处理，不是 Lab7 实现错误 |

---

## 六、实验总结与收获

### 对操作系统的理解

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

OS 原理中很重要、但本实验没有对应上的知识点：

1. **多核同步**：自旋锁、原子操作、内存屏障、每 CPU 变量、RCU、跨核 IPI。
2. **可中断睡眠与信号**：`wait_event_interruptible`、`ERESTARTSYS`、超时睡眠、优先级继承。
3. **Mesa 与 Hoare 的工程差异**：POSIX 条件变量通常要求在 `while` 循环中检查条件，而本实验的 Hoare 管程可以在 `if` 后直接继续。
4. **完整死锁检测与恢复**：资源分配图、银行家算法、死锁检测器；本实验只做简化等待图探测，不实现资源抢占/回滚。
5. **完整 RCU**：per-CPU 读侧计数、静默态、宽限期加速、回调线程、内存屏障和 `kfree_rcu`。
6. **优先级反转与实时调度**：优先级继承、优先级天花板、EDF/RM。
7. **无锁数据结构**：CAS、ABA 问题、hazard pointer、RCU 保护的数据结构。

### AI 协作开发的经验

1. **先把结构体贴进 `[RELY]`**：条件变量和管程的字段很多，AI 很容易凭记忆写出 `cv->owner->mutex` 之外的错误字段；把真实定义贴进去后，生成代码的字段名基本一次正确。
2. **把“不能动什么”写进 `[PROMPT]`**：例如“不要覆盖 Lab7 的 timer 逻辑”“不要把 `mm_lock` 搬进来”“测试注入只能在临时副本”，这些约束比“请实现条件变量”更能避免返工。
3. **用 `[SPECIFICATION]` 写边界**：`cond_signal` 在 `count == 0` 时必须是空操作、`cond_wait` 返回时必须重新持有管程、`do_sleep(0)` 必须立即返回，这些边界是测试最容易抓到的点。
4. **先生成最小实现，再用测试反推**：`tools/test_lab7.c` 的检查非常具体（`mutex.value`、`next_count`、`cv.count`），先让代码通过语义走查，再逐项对照测试，比一次性写大段代码更可靠。
5. **Challenge 与必做路径隔离**：Challenge 1/2 用 `#ifdef LAB7_CHALLENGE` 隔离，默认 `make grade` 仍走原来的必做路径；挑战自测由 `make challenge` 单独构建，避免挑战代码的编译问题影响必做评分。

---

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

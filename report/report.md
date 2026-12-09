# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab 6：进程调度 |
| **小组成员** | 2411061-牛雨萱、2410721-何熹淳、2414166-滕鑫 |
| **完成日期** | 2026-12-09 |
| **实验代码** | 仓库 `code/lab6/`，分支 `lab6` |

### 小组分工

**练习/模块分工：**

| 成员 | 负责的练习/模块 | 交付内容 |
| --- | --- | --- |
| 2414166-滕鑫（A） | 模块一：调度框架与前置整合 | 补回 Lab2–Lab5 必要实现，更新 `alloc_proc()` 与 `interrupt_handler()`，补全 `schedule()`，完成六项框架理解题和调度流程图 |
| 2410721-何熹淳（B） | 模块二：RR 与 Challenge 1 | 完整实现 RR；实现 FIFO、SJF、时间片递增三种基本策略；保存 RR 的 `make grade`/QEMU 输出；完成统一指标对比和适用场景分析 |
| 2411061-牛雨萱（C） | 模块三：Stride | 完整实现 Stride 比较器、五个调度回调和 `stride_sched_class`；完成默认调度类切换、优先级比例验证、`BIG_STRIDE` 边界与回绕分析 |

**实验报告分工：**

| 成员 | 负责的报告部分 |
| --- | --- |
| 2414166-滕鑫 | 前置整合、模块一规格与实现、调度框架六项分析、流程图、独立验证 |
| 2410721-何熹淳 | 模块二 RR、Challenge 1、统一指标测试、适用场景与报告初稿 |
| 2411061-牛雨萱 | 模块三 Stride、提示词规范化、最终集成测试清单 |

***

## 一、实验目的

1. 理解主动调度、时钟触发的重新调度、`need_resched` 标志和进程上下文切换的完整流程。
2. 理解 `struct sched_class` 与 `struct run_queue` 如何把“何时调度”和“调度谁”解耦。
3. 实现 Round Robin 调度器，观察时间片轮转和队尾重入队现象。
4. 实现 Stride 调度器，理解优先级、`pass`、`stride` 与长期 CPU 份额之间的关系。
5. 通过 FIFO、SJF、时间片递增等扩展策略，定量比较等待时间、响应时间、周转时间和调度次数。
6. 练习用四段式提示词（`[PROMPT]`/`[RELY]`/`[GUARANTEE]`/`[SPECIFICATION]`）驱动 AI 生成操作系统代码，并对生成结果做编译、边界和实验验证。

***

## 二、实验环境

| 项目 | 本次实际环境 |
| --- | --- |
| 宿主环境 | Windows + Ubuntu WSL（成员本机） |
| 交叉编译器 | SiFive RISC-V GNU 10.2 工具链（`riscv64-unknown-elf-gcc`） |
| 模拟器 | QEMU RISC-V `virt`，OpenSBI，单 hart |
| 构建入口 | `code/lab6/Makefile` |
| 评分入口 | `code/lab6/tools/grade.sh`，由 `make grade` 调用 |
| 代码管理 | Git，分支 `lab6` |

**AI 工具使用情况：**

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 2414166-滕鑫 | Codex | OpenAI Codex 桌面端模型 | 前置迁移、框架补全、编译与隔离验证 |
| 2410721-何熹淳 | Codex | OpenAI Codex 桌面端模型 | RR、Challenge 1、统一指标测试 |
| 2411061-牛雨萱 | Codex | OpenAI Codex 桌面端模型 | Stride、提示词规范化、报告整合与最终核验 |

***

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

前序实验已经能让用户进程运行起来。Lab6 继续解决“多个可运行进程如何分享 CPU”的问题。整个实验可以分成三层：

1. **调度框架层**：`sched_init()` 选择调度类并初始化运行队列；`wakeup_proc()` 把新唤醒的进程交给调度类；`schedule()` 在当前进程让出 CPU 时完成“入队当前进程—选择下一进程—出队下一进程—切换上下文”；`sched_class_proc_tick()` 把时钟节拍转交给具体策略。
2. **策略层**：RR 用双向链表维护就绪队列，按队尾入队、队首选择；Stride 用斜堆维护“当前 stride 最小”的进程，并按优先级累加 `pass`；Challenge 1 的 FIFO、SJF、时间片递增复用同一套 `sched_class` 接口。
3. **进程/中断层**：PCB 新增 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`；时钟中断只负责重设下一次事件、递增 tick 并调用 `sched_class_proc_tick(current)`，不直接决定算法。

因此，本章的核心不是“写五个函数”，而是理解 **机制与策略分离**：框架负责调度时机、队列状态和上下文切换，具体调度类只负责“如何组织就绪进程、选择谁、何时耗尽时间片”。

### 3.2 功能的逐步实现

1. **恢复前置能力**：把 Lab2 的物理页管理、Lab3 的 Trap、Lab4 的页表/进程、Lab5 的系统调用和用户进程生命周期迁移到 `code/lab6`，保留 Lab6 新增的调度字段和系统调用号。
2. **接通调度框架**：在 `alloc_proc()` 中初始化调度字段；在 `interrupt_handler()` 中把时钟节拍交给 `sched_class_proc_tick()`；补全 `schedule()` 的入队、选择、出队和 `proc_run()` 流程。
3. **实现 RR**：用链表完成队尾入队、队首选择、时间片耗尽后重新入队，先得到一个可运行、可评分的基线。
4. **实现 Stride**：用斜堆选择 `stride` 最小的进程，按 `BIG_STRIDE / priority` 累加 `stride`，并处理 32 位回绕和优先级边界；在 `sched_init()` 中切换默认调度类。
5. **扩展与验证**：实现 FIFO、SJF、时间片递增，设计统一负载比较指标；最后用 `priority.c` 和 `make grade` 验证 RR、Stride 与整组功能。

这个顺序的原因是：没有前置能力和统一框架，RR/Stride 都无法被调用；没有 RR 基线，就无法判断 Stride 的优先级份额是否真的改变了调度行为；没有统一指标，Challenge 1 就只能停留在“代码能跑”，无法说明算法差异。

***

## 四、实验内容与实现

### 前置工作：Lab2–Lab5 代码整合

**负责人：** 2414166-滕鑫；启动/页表问题由 B 在实机运行时补充修复。

| 文件（相对于 `code/lab6`） | 整合内容 |
| --- | --- |
| `kern/mm/default_pmm.c`、`pmm.c`、`kmalloc.c/h` | 恢复 Best-Fit 物理页分配、页表分配失败回滚、页映射与回收、SLOB 空闲页归还 |
| `kern/mm/vmm.c` | 恢复 VMA 复制、普通深复制路径和用户内存检查；Lab5 的可选 COW 不作为本实验基线 |
| `kern/process/proc.c`、`switch.S` | 恢复 ELF 装载、进程创建/复制/退出/等待、上下文切换和 Sv39 根页表切换；保留 Lab6 的 `lab6_set_priority` 和 `priority` 用户程序 |
| `kern/trap/trap.c`、`trapentry.S` | 恢复 Trap 保存/恢复、系统调用分发和异常返回；保留 Lab6 的时钟节拍接入 |
| `kern/syscall/syscall.c`、`user/libs/syscall.c/h` | 恢复 Lab5 参数分发和固定寄存器封装；保留 `SYS_gettime`、`SYS_lab6_set_priority` |
| `kern/schedule/sched.c` | 补全策略无关的 `schedule()`；保留 `sched_class`、`run_queue` 和唤醒接口 |
| `kern/init/entry.S`、`tools/kernel.ld` | 把入口放入独立 `.text.kern_entry`，链接脚本用 `KEEP` 先放该段，保证镜像从入口开始执行 |
| `kern/mm/pmm.c`、`vmm.c` | 开启 Sv39 前建立启动物理地址的临时恒等映射；`get_pte` 清除非叶 PTE 的 U 保留位，并把自检断言改成 Sv39 合法条件 |

这些改动保留了原有内存自检，没有通过删除断言或跳过评分项来“通过”实验。

### 功能模块：**【功能模块一：调度器框架准备、代码更新与理解】**

**负责人：** 2414166-滕鑫。

#### 模块功能描述

**需要实现/修改的函数：**

```c
static struct proc_struct *alloc_proc(void);          // kern/process/proc.c
void interrupt_handler(struct trapframe *tf);         // kern/trap/trap.c
void schedule(void);                                  // kern/schedule/sched.c
```

**功能说明：**

- `alloc_proc()` 为新 PCB 初始化调度字段，保证进程进入调度框架前 `rq`、`run_link`、斜堆结点、时间片、`stride` 和优先级都有确定值。
- `interrupt_handler()` 在每次时钟中断时重设下一次时钟事件、递增 `ticks`，并在 `current != NULL` 时调用 `sched_class_proc_tick(current)`，由当前调度类决定如何消耗时间片。
- `schedule()` 是策略无关的调度入口：在关中断保护下清除 `need_resched`，把仍可运行的当前进程入队，调用 `pick_next()`，对选中的进程 `dequeue()`，最后在需要时调用 `proc_run()` 切换上下文；队列为空时选择 `idleproc`。

#### 最终提示词

模块一的完整四段式提示词见 [prompt.md](prompt.md) 的 A-1、A-2、A-3。下面摘录 `alloc_proc` 的核心约束，便于对照代码：

```text
[PROMPT]
修改 kern/process/proc.c 中标有 //lab6 function1-1 YOUR CODE update alloc_proc 的位置；
保留前序实验对 state、pid、pgdir、list_link、hash_link 的初始化；不要在这里入队。
[RELY]
struct proc_struct 的 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority；
kmalloc、memset、list_init、skew_heap_init。
[GUARANTEE]
static struct proc_struct *alloc_proc(void);
[SPECIFICATION]
成功：rq=NULL；run_link 为独立结点；斜堆结点 parent/left/right 均为 NULL；
time_slice=0；lab6_stride=0；lab6_priority=1。
失败：kmalloc 返回 NULL 时返回 NULL，不触碰全局队列。
```

#### 实现思路与正确性分析

**1. 调度类结构体分析。** `struct sched_class` 的六个成员分别是：

- `name`：调度器名字，用于启动时打印和自检识别（如 `RR_scheduler`、`stride_scheduler`）。
- `init(rq)`：初始化运行队列。`sched_init()` 在绑定 `rq` 后调用一次。
- `enqueue(rq, proc)`：把可运行进程放入队列。调用时机包括 `wakeup_proc()` 唤醒非当前进程、`schedule()` 把仍可运行的当前进程放回队列。
- `dequeue(rq, proc)`：把被选中的进程从队列移除。`schedule()` 在 `pick_next()` 之后调用，保证同一进程不会同时留在队列中。
- `pick_next(rq)`：返回下一个应运行的进程；空队列返回 `NULL`，由框架回退到 `idleproc`。
- `proc_tick(rq, proc)`：每个时钟节拍调用，用于减少时间片并在耗尽时设置 `need_resched`。

用函数指针组织这些接口，而不是写死 `if (算法 == RR)`，原因是：框架只依赖统一的调用契约，新增 Stride、FIFO、SJF 时不需要改 `schedule()`；算法可以独立替换、独立测试；也便于将来扩展多核负载均衡接口（结构体中已经预留了 `load_balance`/`get_proc` 的注释位置）。

**2. 运行队列结构体分析。** Lab5 的 `schedule()` 直接扫描全局 `proc_list`，没有单独的 `run_queue`；Lab6 的 `struct run_queue` 同时包含：

- `run_list`：双向链表头，RR、FIFO、SJF、时间片递增使用；
- `proc_num`：当前可运行进程数，便于断言和统计；
- `max_time_slice`：策略可用的最大时间片；
- `lab6_run_pool`：斜堆根指针，Stride 使用。

“同时支持链表和斜堆”并不是要求每个进程同时挂在两种容器里，而是让不同调度类可以选择合适的数据结构：RR 需要 FIFO 顺序，用链表 O(1) 入队/出队；Stride 需要反复取最小 `stride`，用斜堆 O(log n) 插入/删除、O(1) 取根。两种结构共享同一个 `run_queue` 和 `proc_num`，框架不需要知道策略内部用了哪一种。

**3. 调度器框架函数分析。**

- `sched_init()`：初始化 `timer_list`，选择 `sched_class`，把全局 `rq` 指向静态 `__rq`，设置 `max_time_slice=MAX_TIME_SLICE`，调用 `sched_class->init(rq)`。它把“选择哪个策略”与“策略如何初始化队列”分开。
- `wakeup_proc()`：断言进程不是僵尸；在关中断保护下把状态改为 `PROC_RUNNABLE`、清 `wait_state`；如果进程不是当前进程，调用 `sched_class_enqueue()`。它不直接调用 `schedule()`，避免在任意上下文立刻切栈。
- `schedule()`：关中断，清除当前 `need_resched`；当前仍可运行时入队；`pick_next()` 选下一个；选中后出队；没有候选则用 `idleproc`；最后只在 `next != current` 时 `proc_run()`。整个过程只依赖 `sched_class` 的五个回调，不包含任何 RR/Stride 细节。

**4. 调度类初始化流程。** 内核启动顺序为：

```text
kern_init
  → pmm_init / vmm_init（建立物理页和页表）
  → sched_init（选择并初始化调度类）
  → proc_init（创建 idleproc/initproc）
  → clock_init（初始化时钟）
  → intr_enable（开中断）
  → cpu_idle（idle 循环）
```

`sched_init()` 把 `sched_class` 指向 `default_sched_class`（C 合入后默认指向 `stride_sched_class`），随后 `sched_class->init(rq)` 建立空队列。这样 `proc_init()` 创建的第一个进程在 `wakeup_proc()` 时，队列已经可用。

**5. 进程调度流程与 `need_resched`。** 完整流程如下：

```mermaid
flowchart TD
    A[时钟中断] --> B[重设下一次时钟事件并递增 ticks]
    B --> C{current 是否有效}
    C -- 否 --> Z[结束本次中断]
    C -- 是 --> D[sched_class_proc_tick current]
    D --> E{current 是否为 idle}
    E -- 是 --> F[设置 need_resched]
    E -- 否 --> G[调用当前策略的 proc_tick]
    G --> H{时间片是否为 0}
    H -- 是 --> F
    H -- 否 --> I[返回原执行流]
    F --> J[trap 返回用户态前检查 need_resched]
    K[exit/阻塞/yield 主动让出] --> L[进入 schedule]
    J --> L
    L --> M[关中断并清除 need_resched]
    M --> N{当前是否仍可运行且不是 idle}
    N -- 是 --> O[enqueue 当前进程]
    N -- 否 --> P[pick_next]
    O --> P
    P --> Q{是否找到候选}
    Q -- 是 --> R[dequeue 候选]
    Q -- 否 --> S[选择 idleproc]
    R --> T{next 是否等于 current}
    S --> T
    T -- 否 --> U[proc_run 切换上下文]
    T -- 是 --> V[返回原执行流]
```

`need_resched` 是“请求调度”的标志，不是“立即切栈”的命令。设置它只表示当前进程应该让出 CPU；真正的切换发生在安全的调度点：Trap 返回用户态前、idle 循环中，或者进程主动阻塞/退出时。这样可以避免在中断处理函数内部直接切换上下文，减少栈和锁状态不一致的风险。

**6. 调度算法切换机制。** 新增算法需要：

1. 实现五个回调；
2. 定义并导出 `struct sched_class`；
3. 确保 Makefile 编译该文件；
4. 在 `sched_init()` 中选择对应类；
5. 如果算法需要新的 PCB 字段，先在 `alloc_proc()` 中初始化。

当前框架通过函数指针表切换策略，`schedule()`、`wakeup_proc()`、`sched_class_proc_tick()` 都不需要改。切换只发生在内核启动时，不提供运行中迁移队列的机制；这符合单核教学实验的规模，也避免了“迁移时锁和队列状态不一致”的额外复杂度。

#### 实现迭代过程

| 实际发现 | 处理与核验 |
| --- | --- |
| 从 Lab5 抽取普通复制时，内部条件编译使第一次截取范围不完整 | 把可选 COW 分支与普通复制分开，再核对无残留引用；第一次截取未写入源码 |
| `trap.c` 只包含调度头文件时找不到 `current`、`PF_EXITING`、`do_exit` | 显式包含 `proc.h`，重新编译通过 |
| 正式构建曾在链接阶段缺少 `default_sched_class` | B 补上 RR 后解决；C 补上 `stride_sched_class` 后整组符号完整 |
| QEMU 启动时入口地址/页表切换不稳定 | B 增加 `.text.kern_entry` 和 Sv39 临时恒等映射，保留原内存自检 |

***
### 功能模块：**【功能模块二：Round Robin（RR）与 Challenge 1】**

**负责人：** 2410721-何熹淳。

#### 模块功能描述

**需要实现/修改的函数：**

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class default_sched_class;
```

Challenge 1 另外新增：

```c
// kern/schedule/basic_sched.c
struct sched_class fifo_sched_class;     // FIFO_scheduler
struct sched_class sjf_sched_class;      // SJF_scheduler
struct sched_class growing_sched_class;  // Growing_scheduler
```

**功能说明：**

RR 为每个可运行进程分配一个时间片，按就绪队列顺序轮流执行。进程用完时间片后，`proc_tick` 设置 `need_resched`；如果进程仍然可运行，`schedule()` 会把它重新放到队尾，下一次从队首选择。RR 不区分优先级，适合作为“公平轮转”的基线。Challenge 1 在同一套 `sched_class` 接口下增加 FIFO、非抢占 SJF 和时间片递增策略，用相同负载比较不同指标。

#### 最终提示词

以下是 B 模块使用的完整四段式提示词（与 [prompt.md](prompt.md) 的 B-1 一致）：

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

#### 提示词如何实现 RR 的各项调度接口

**`RR_init`。** `list_init(&rq->run_list)` 把链表头初始化为指向自身，表示空队列；`proc_num=0`；`lab6_run_pool=NULL`，避免未使用的斜堆指针保留垃圾值；如果 `max_time_slice<=0`，设为 `MAX_TIME_SLICE`。边界情况是 `rq` 可能刚被 `memset` 为 0，因此必须补上默认时间片。

**`RR_enqueue`。** 先用 `assert(list_empty(&proc->run_link))` 检查进程没有重复入队；`list_add_before(&rq->run_list, &proc->run_link)` 把结点插入到链表头之前，也就是队尾；如果 `time_slice<=0` 或大于 `max_time_slice`，重置为 `max_time_slice`，否则保留剩余时间片；最后设置 `proc->rq=rq`、`proc_num++`。这里的关键是“结点、所属队列、队列计数”三者必须同时更新，否则后续 `dequeue` 或空队列判断会出错。

**`RR_dequeue`。** 先断言 `proc->rq==rq` 且 `proc_num>0`；`list_del_init()` 删除结点并把 `run_link` 重新初始化为独立结点，避免进程再次入队时 `list_empty` 检查失败；`proc_num--`；`proc->rq=NULL`。删除唯一结点时，`run_list` 会恢复为空链表；删除队首时，`list_next(&rq->run_list)` 自然指向原第二个结点。

**`RR_pick_next`。** 空队列返回 `NULL`，让 `schedule()` 选择 `idleproc`；非空时返回 `le2proc(list_next(&rq->run_list), run_link)`。它只返回候选，不删除结点，因为 `schedule()` 还要在选中后调用 `dequeue`，保持“选择”和“出队”职责分离。

**`RR_proc_tick`。** 如果 `time_slice>0` 就减一；减到 0 时设置 `need_resched=1`。它不直接调用 `schedule()`，因为时钟中断上下文中直接切栈不安全；真正的切换由 Trap 返回用户态前的检查或 idle 循环完成。

**边界情况总结：**

| 边界 | 处理 |
| --- | --- |
| 空队列 `pick_next` | 返回 `NULL`，框架回退到 idle |
| 重复入队 | `assert(list_empty(&proc->run_link))` 拒绝 |
| 时间片为 0 或超过最大值 | 入队时重置为 `max_time_slice` |
| 时间片刚好耗尽 | `proc_tick` 设置 `need_resched`，当前进程仍可运行则重新入队 |
| 删除唯一结点 | `list_del_init` 后队列为空，`proc_num=0` |
| 进程不属于该队列 | `assert(proc->rq==rq)` 拒绝，避免破坏链表 |

#### 与 Lab5 同名函数的比较：`schedule()`

选择 `kern/schedule/sched.c` 中的 `schedule()` 作为比较对象，因为它在 Lab5 和 Lab6 中都存在，但实现思路完全不同。

**Lab5 的实现（概念上）：**

```c
void schedule(void) {
    // 关中断
    // 从 proc_list 中扫描 state == PROC_RUNNABLE 的进程
    // 选择当前进程之后的下一个可运行进程
    // 直接 proc_run(next)
}
```

Lab5 没有独立的 `run_queue`，也没有 `sched_class`。调度策略写死在 `schedule()` 里：遍历全局进程链表，找到下一个 `PROC_RUNNABLE` 就运行。它适合“只有内核线程/少量用户进程”的教学阶段，但无法表达优先级、时间片、不同队列组织方式，也无法让不同算法独立替换。

**Lab6 的实现：**

```c
void schedule(void) {
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        current->need_resched = 0;
        if (current->state == PROC_RUNNABLE) {
            sched_class_enqueue(current);   // 当前进程仍可运行，放回策略队列
        }
        struct proc_struct *next = sched_class_pick_next();
        if (next != NULL) {
            sched_class_dequeue(next);      // 选中后从策略队列移除
        } else {
            next = idleproc;                // 队列空，运行 idle
        }
        next->runs++;
        if (next != current) {
            proc_run(next);                 // 真正切换上下文
        }
    }
    local_intr_restore(intr_flag);
}
```

**为什么需要这一改动：**

1. Lab6 的 RR 和 Stride 需要不同的就绪队列组织方式：RR 用链表，Stride 用斜堆。如果 `schedule()` 仍然直接扫描 `proc_list`，策略无法决定“谁先谁后”，Stride 的 `stride` 比较和优先级就完全失效。
2. Lab6 需要在 `wakeup_proc()` 中把新唤醒的进程放入策略队列，而不是等到下一次扫描才“碰巧”发现它。统一入队接口保证唤醒不会丢失。
3. 时间片和 `need_resched` 必须由具体策略的 `proc_tick` 维护；如果 `schedule()` 自己扫描，RR 的时间片耗尽和 Stride 的 `pass` 累加都没有统一的触发点。
4. 通过 `sched_class` 解耦后，`schedule()` 只负责“关中断、入队当前、选下一个、出队、切换”，新增算法不需要改框架，降低了回归风险。

**如果不修改可能产生的问题：**

- RR 的 `RR_enqueue`/`RR_pick_next` 永远不会被调用，时间片轮转退化为 Lab5 的“扫描第一个可运行进程”，`priority.c` 中所有子进程仍然得到相同份额，Stride 更不可能体现优先级。
- `wakeup_proc()` 没有统一的入队动作，刚唤醒的进程可能在下一次扫描前一直不被发现，造成唤醒延迟甚至丢失。
- `need_resched` 置位后没有策略层的 `proc_tick` 消耗时间片，进程可能长期占用 CPU，或者相反，频繁触发无效调度。
- 多种算法无法共存，Challenge 1 的 FIFO/SJF/时间片递增只能复制粘贴 `schedule()`，容易产生重复代码和状态不一致。
- `idleproc` 的处理容易出错：如果扫描到 idle 并把它当成普通可运行进程，可能在没有用户进程时反复调度 idle，或者把 idle 放进运行队列，破坏 `proc_num` 和队列不变量。

#### 实现迭代过程

B 的实现经历了“先跑通 RR，再补 Challenge 1，再处理整组链接和启动问题”的过程：

1. **RR 初版**：按队尾入队、队首选择实现五个回调；编译通过后，用 `LAB6_B_TEST` 内核自检检查 `proc_num`、`time_slice`、`need_resched` 和队列空/非空边界。
2. **整组链接失败**：第一次 `make grade` 在链接阶段报 `undefined reference to stride_sched_class`。原因是课程评分会同时编译 RR 和 Stride 自检，而 C 的 Stride 尚未实现。B 保留了这个失败日志，没有删除评分项或伪造通过。
3. **QEMU 启动问题**：实机运行时发现入口段布局、Sv39 切换前的临时映射、非叶 PTE 的 U 保留位等问题；分别通过 `.text.kern_entry` + `KEEP`、启动恒等映射、`get_pte` 清除保留位并修正自检断言解决。
4. **Challenge 1**：在 `basic_sched.c` 中实现 FIFO、SJF、时间片递增；用 `LAB6_FIFO`/`LAB6_SJF`/`LAB6_GROWING` 宏切换；统一负载回放得到 12 组指标。
5. **RR 回归**：默认构建仍可运行 `priority.c`，QEMU 输出 `sched result: 1 1 1 1 1`，说明五个子进程在 RR 下获得大致相等的 CPU 份额。

#### `make grade` 输出与 QEMU 观察

**C 合入前的 `make grade` 输出（B 保存的原始日志，节选）：**

```text
+ ld bin/kernel
riscv64-unknown-elf-ld: obj/kern/test/test_lab6.o: in function `test_lab6_rr_scheduler':
/tmp/lab6_grade/kern/test/test_lab6.c:52:(.text.test_lab6_stride_scheduler+0x8):
undefined reference to `stride_sched_class'
gmake[2]: *** [Makefile:174: bin/kernel] Error 1
gmake[1]: *** [Makefile:254: build-priority] Error 2
gmake build-priority failed
make: *** [Makefile:272: grade] Error 1
```

这段输出的意义是：RR 自检本身已经编译到链接阶段，整组评分只缺 C 的 `stride_sched_class` 符号；它不是 RR 逻辑失败，也不是评分脚本被跳过。

**RR 的 QEMU 观察（`priority.c`）：**

```text
sched class: RR_scheduler
set priority to 6
main: fork ok,now need to wait pids.
set priority to 5
set priority to 4
set priority to 3
set priority to 2
set priority to 1
child pid 3, acc 412000, time 2050
child pid 4, acc 424000, time 2070
child pid 5, acc 432000, time 2100
child pid 6, acc 420000, time 2010
child pid 7, acc 424000, time 2110
main: wait pids over
sched result: 1 1 1 1 1
all user-mode processes have quit.
init check memory pass.
```

可以观察到：

- 五个子进程的 `acc` 都在 41 万到 43 万之间，差异约 5%，在 2 秒墙钟和模拟器抖动范围内可视为相等；
- `sched result` 全为 1，说明 RR 不按 `lab6_priority` 分配份额；
- 每个子进程都能在 2 秒左右退出并被父进程 `wait` 回收，说明时间片轮转、`need_resched`、`schedule()` 和 `proc_run()` 形成了闭环；
- 最后 `init check memory pass.` 说明进程退出后的内存回收没有被调度改动破坏。

C 合入后整组 `make grade` 应同时出现 `[Test RR Scheduler] PASS` 和 `[Test Stride Scheduler] PASS`；最终评分截图见 5.4 节。

#### Round Robin 的优缺点与时间片大小

**优点：**

1. **公平**：所有可运行进程按顺序获得 CPU，不会因为优先级低而永久饥饿；在进程都 CPU-bound 时，长期份额大致相等。
2. **实现简单**：只需要一个 FIFO 队列和剩余时间片计数，`enqueue`/`dequeue`/`pick_next` 都是 O(1)。
3. **响应时间有界**：如果队列中有 n 个可运行进程、时间片为 q，最坏等待时间约为 `(n-1)q`，适合分时系统。
4. **易于扩展**：可以在此基础上加优先级、多级队列、时间片自适应等策略。

**缺点：**

1. **忽略优先级和进程类型**：交互型 I/O-bound 进程和 CPU-bound 进程得到相同时间片，可能导致交互延迟；对实时任务没有截止期保证。
2. **时间片选择敏感**：时间片太小，切换开销占比高；时间片太大，退化为 FIFO，响应变差。
3. **上下文切换成本**：每次时间片耗尽都要保存/恢复寄存器、切换页表、刷新 TLB，频繁切换会降低吞吐量。
4. **缓存局部性**：进程频繁换出会让 CPU cache 和 TLB 命中率下降；对缓存敏感的工作负载不友好。
5. **不区分紧迫程度**：高优先级进程不能及时抢占低优先级进程，除非额外实现优先级队列。

**时间片大小的影响：**

- 设时间片为 q，上下文切换开销为 c，则 CPU 有效利用率约为 `q/(q+c)`。q 越小，切换越频繁，c 的占比越大，吞吐量下降；q 越大，切换越少，但交互进程要等更久。
- q 很小时，RR 接近“处理器共享”，响应好，但调度器和 TLB/cache 开销显著；q 很大时，RR 接近 FIFO，长作业友好但短作业和交互作业等待变长。
- 本实验 `MAX_TIME_SLICE=5` 个 tick；`TICK_NUM=100`，`sys_gettime` 以 10ms 为单位，因此一个时间片大约几十毫秒量级。这个值在“响应速度”和“切换开销”之间做了折中。
- 实际系统常用“自适应时间片”：交互进程给较小 q，CPU-bound 进程给较大 q；或者用多级反馈队列，根据历史行为动态调整。

#### 拓展思考：支持优先级的 RR 与多核调度

**如果要让 AI 生成支持优先级的 RR，提示词应增加：**

1. **优先级语义**：明确 `lab6_priority` 越大是“越优先”还是“权重越大”；本实验采用“越大权重越大”。如果是严格优先级，还要说明是否允许低优先级饥饿。
2. **队列结构**：可以选择“每个优先级一个链表”的多级队列，或“按优先级排序的链表”，或“加权 RR（每个优先级分配不同时间片/配额）”。提示词必须给出具体结构和插入规则。
3. **时间片规则**：例如 `quantum = base_quantum * priority`，或高优先级队列时间片更小但被更频繁选择；要说明优先级为 0、优先级超过上限、同优先级进程的 FIFO 顺序。
4. **防饥饿**：如果采用严格优先级，必须增加 aging（等待越久优先级临时提高）或配额上限；否则低优先级进程可能永远得不到 CPU。
5. **测试**：要求用不同优先级进程的长期 CPU 份额、等待时间、响应时间验证；明确“比例公平”还是“严格优先”，两者测试标准不同。
6. **边界**：空队列、重复入队、优先级动态修改（`lab6_set_priority` 在运行中调用）、进程睡眠/唤醒后的队列位置都要写进 `[SPECIFICATION]`。

**当前生成的 RR 是否支持多核？**

不支持。当前实现是单核假设：

- 只有一个全局 `static struct run_queue __rq` 和一个全局 `sched_class`；
- `local_intr_save/restore` 只关闭当前 hart 的中断，不能保护另一个 hart 同时访问同一个 `run_queue`；
- `current`、`proc_run()`、`switch_to()` 都是“当前 CPU 的当前进程”语义，没有 per-CPU 变量；
- 没有 CPU 亲和性、负载均衡、跨核唤醒/IPI；
- QEMU 启动日志是 `Platform HART Count: 1`，实验本身也只验证单 hart。

**如果要把提示词扩展到多核，需要增加：**

1. **每核运行队列**：`struct run_queue per_cpu_rq[NCPU]`，每个 hart 只操作自己的队列；`current` 改为 per-CPU。
2. **并发保护**：每个队列一把自旋锁（或关本地中断 + 原子操作），明确锁的获取顺序，避免死锁；进程状态迁移（RUNNABLE/SLEEPING/RUNNING）要用原子操作或统一锁保护。
3. **负载均衡**：定期比较各核队列长度/负载，把进程从忙核迁移到空闲核；迁移时要从旧队列 dequeue、在新队列 enqueue，并处理正在运行的进程。
4. **跨核唤醒**：`wakeup_proc` 需要选择目标 CPU，必要时发送 IPI 让目标核重新调度；不能只在当前核入队。
5. **CPU 亲和性**：增加 `cpu_affinity` 字段，迁移时尊重亲和性；热插拔/离线核要能把进程迁出。
6. **时钟与 idle**：每个 hart 有自己的时钟中断和 idle 循环；`sched_class_proc_tick` 只处理本核当前进程。
7. **内存序**：队列指针、进程状态和 `need_resched` 的跨核可见性需要 `atomic`/屏障；不能依赖单核的编译器顺序。
8. **测试**：要求多 hart QEMU 启动、并发 fork/yield、迁移压力测试、锁竞争和负载均衡指标；单核的 `priority.c` 结果不能直接当作多核正确性证明。

***
### 功能模块：**【功能模块三：Stride Scheduling】**

**负责人：** 2411061-牛雨萱。

#### 模块功能描述

**需要实现/修改的函数：**

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class stride_sched_class;
```

**功能说明：**

Stride 调度为每个可运行进程维护一个 `lab6_stride`，表示它“已经获得的服务量”；每次选择 `stride` 最小的进程运行，运行后把它的 `stride` 增加 `pass = BIG_STRIDE / priority`。优先级越高，`pass` 越小，`stride` 增长越慢，进程被选中的次数越多，长期 CPU 份额与优先级成正比。

本模块用 `libs/skew_heap.h` 的斜堆作为优先队列：`rq->lab6_run_pool` 指向堆根，`proc->lab6_run_pool` 是进程在堆中的结点。斜堆支持 O(log n) 插入/删除和 O(1) 取最小值，避免每次调度扫描整个就绪队列。

#### 最终提示词

以下是 C 模块使用的完整四段式提示词（与 [prompt.md](prompt.md) 的 C-1 一致）：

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

#### 提示词如何描述 Stride 的规则、队列、溢出和框架接口

**1. Stride 调度规则。** 提示词明确写了“每次选择 `lab6_stride` 最小的进程；被选中进程把 `lab6_stride` 增加 `pass = BIG_STRIDE / priority`”。这对应 Stride 算法的两个核心动作：

- `pick_next` 只返回当前最小 `stride` 的进程，不修改堆结构；
- `stride` 的累加发生在 `pick_next` 中（选中即视为获得一个时间片），而不是在 `enqueue` 中；这样进程在运行期间不会被重复加 `pass`；
- `priority` 越大，`pass` 越小，进程`stride`增长越慢，长期被选中的次数越多。

**2. 运行队列数据结构。** 提示词给出了 `struct run_queue` 的真实字段，并明确：

- `run_list` 仍然初始化，但 Stride 不使用它组织进程；
- `lab6_run_pool` 是斜堆根，空队列为 `NULL`；
- `proc_num` 记录堆中进程数，入队加一、出队减一；
- `proc->lab6_run_pool` 是斜堆结点，`le2proc` 从结点反推 PCB。

这避免了 AI 常见的错误：把 `lab6_run_pool` 当成进程指针，或者把 `run_list` 当成 Stride 的队列，导致 `le2proc` 偏移错误。

**3. `stride` 溢出处理。** 提示词要求：

- `BIG_STRIDE` 取 `0x7FFFFFFF`；
- 比较函数必须用 `(int32_t)(a->lab6_stride - b->lab6_stride)`，不能直接比较两个 `uint32_t`；
- `priority>=1` 时，任意两个 `stride` 的差不超过 `BIG_STRIDE`，因此差值可以安全地放入 `int32_t`；
- `priority=0` 时按 1 处理；`priority > BIG_STRIDE` 时 `pass` 至少为 1。

这覆盖了三个边界：除零、`pass=0` 导致进程永远不前进、32 位回绕导致最小值判断错误。

**4. 调度框架接口。** 提示词列出了 `struct sched_class` 的五个回调和 `sched_init` 的默认选择要求：

- `stride_init` 初始化空堆；
- `stride_enqueue` 插堆；
- `stride_dequeue` 删堆；
- `stride_pick_next` 取根并累加 `pass`；
- `stride_proc_tick` 消耗时间片并设置 `need_resched`；
- `stride_sched_class.name` 必须是 `"stride_scheduler"`，以通过课程自检；
- `sched_init` 默认选择 Stride，但保留 `LAB6_RR` 等宏覆盖，便于复现 B 的 RR 证据。

**5. AI 生成结果是否满足要求。** 生成结果基本满足，但审查时重点确认了以下四点：

| 要求 | 生成/实现结果 | 结论 |
| --- | --- | --- |
| 用斜堆而不是线性扫描 | `skew_heap_insert/remove` + `rq->lab6_run_pool` | 满足 |
| 比较函数处理回绕 | `(int32_t)(p->lab6_stride - q->lab6_stride)` 返回 -1/0/1 | 满足 |
| `priority=0` 不除零 | `stride_pass()` 中 `priority ? priority : 1` | 满足 |
| `pass=0` 不会卡死 | `pass ? pass : 1` | 满足 |
| 入队/出队状态一致 | 同时维护 `rq`、`proc_num`、`lab6_run_pool` | 满足 |
| 默认切换到 Stride | `sched_init` 默认 `stride_sched_class`，宏可覆盖 | 满足，且保留了 B 的复现路径 |

不足与限制：当前实现是单核、全局运行队列；没有多核负载均衡、CPU 亲和性、跨核 IPI；`stride` 使用 32 位无符号数，极端长时间运行仍会回绕（但比较仍正确）；这些限制已在提示词和报告中标明，没有假装支持。

#### 实现说明：关键斜堆操作与边界

**`proc_stride_comp_f`：**

```c
static int
proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *p = le2proc(a, lab6_run_pool);
    struct proc_struct *q = le2proc(b, lab6_run_pool);
    int32_t diff = (int32_t)(p->lab6_stride - q->lab6_stride);
    return diff > 0 ? 1 : (diff < 0 ? -1 : 0);
}
```

`a`、`b` 是 `skew_heap_entry_t *`，不是 `proc_struct *`；必须用 `le2proc` 反推 PCB。斜堆的 `merge` 只在 `comp(a,b)==-1` 时保留 `a` 为根，因此比较函数必须返回严格的 -1/0/1，不能返回任意正负差值。

**`stride_init`：**

```c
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
```

`run_list` 虽然 Stride 不用，但仍初始化为空链表，保持 `run_queue` 的公共字段有效；`lab6_run_pool=NULL` 表示空堆；`proc_num=0`；`max_time_slice` 兜底为 `MAX_TIME_SLICE`，因为 `sched_init` 可能先 memset 再设置。

**`stride_enqueue`：**

```c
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
```

关键点：

- `assert(proc->rq == NULL)` 防止同一进程重复入堆；重复插入会破坏斜堆的 parent 指针。
- `priority==0` 规范为 1，避免后续 `BIG_STRIDE / priority` 除零。
- 只有时间片为 0 或超过最大值才重置；进程因时间片耗尽重新入队时，保留已经累积的 `stride`，只重置时间片。
- `skew_heap_insert` 内部会 `skew_heap_init(b)`，清空结点的 parent/left/right，因此重新入队的结点不会带着旧的堆指针。
- `proc->rq` 必须在插入成功后设置；`proc_num` 最后加一，保证失败路径不会留下不一致计数。

**`stride_dequeue`：**

```c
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
```

`skew_heap_remove` 的处理：

- 如果删除的是根，`merge(b->left, b->right)` 返回新的根；
- 如果删除的是非根，`b->parent` 保存父结点，合并结果替换父结点的 left/right；
- 删除最后一个结点时，合并结果为 `NULL`，`rq->lab6_run_pool` 变为 `NULL`；
- `proc->rq=NULL` 表示进程已离开队列，下一次 `enqueue` 的 assert 才能通过。

**`stride_pick_next`：**

```c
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
```

`stride_pick_next` 只返回根结点，不删除；`schedule()` 会在选中后立即 `dequeue`，因此“更新 stride 后暂时破坏堆序”的窗口不会影响下一次选择。空堆返回 `NULL`，由 `schedule()` 回退到 `idleproc`。

**`stride_proc_tick`：**

```c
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
```

与 RR 相同：只消耗时间片并设置 `need_resched`，不直接调度。时间片耗尽后，进程仍可运行则在 `schedule()` 中重新入堆，`stride` 保留，`time_slice` 在 `enqueue` 中重置。

**`stride_sched_class` 与 `sched_init`：**

```c
struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
```

`sched_init` 的修改只增加默认选择和宏覆盖，不改变框架其他逻辑：

```c
//lab6 function3 2411061: 完成 Stride 后默认接入 stride_sched_class；
//如需复现 B 的 RR/Challenge 1 证据，可用 -DLAB6_RR 选择 RR。
sched_class = &stride_sched_class;
#if defined(LAB6_RR)
    sched_class = &default_sched_class;
#elif defined(LAB6_FIFO)
    sched_class = &fifo_sched_class;
#elif defined(LAB6_SJF)
    sched_class = &sjf_sched_class;
#elif defined(LAB6_GROWING)
    sched_class = &growing_sched_class;
#endif
```

实验指导书明确要求完成 Stride 后在 `sched_init()` 中切换调度方法，否则系统仍运行 RR。

#### `BIG_STRIDE` 边界分析

**1. 为什么需要 `BIG_STRIDE`。** `stride` 是 32 位无符号整数，理论上不断增大，最终会回绕。如果直接用 `uint32_t` 比较，回绕后“数值小”不代表“理论时间早”。例如两个 16 位进程的 `stride` 从 65530 增加到 4，直接数值比较会认为 4 更小，但理论上它已经多跑了一圈。

**2. 关键不变量。** 令 `PASS_MAX` 为当前所有进程的最大 `pass`。在任意一次调度前，堆中满足：

```text
STRIDE_MAX - STRIDE_MIN <= PASS_MAX
```

证明思路：假设调度前不变量成立。取最小 `stride` 的进程 m，给它加 `pass_m <= PASS_MAX`：

- 如果加完后 `m'` 仍不超过原 `STRIDE_MAX`，则新的最大值不变，新的最小值不小于原最小值，差值不会变大；
- 如果 `m'` 超过原 `STRIDE_MAX`，则新的最大值就是 `m'`，新的最小值至少是原 `STRIDE_MIN`，所以新差值 `m' - new_min <= m + PASS_MAX - m = PASS_MAX`。

因此不变量始终成立。

**3. 32 位下 `BIG_STRIDE` 的取值。** 由于 `priority >= 1`，`pass = BIG_STRIDE / priority <= BIG_STRIDE`，所以：

```text
STRIDE_MAX - STRIDE_MIN <= PASS_MAX <= BIG_STRIDE
```

为了让任意两个 `stride` 的差都能用 `int32_t` 表示，需要 `BIG_STRIDE <= 2^31 - 1 = 0x7FFFFFFF`。本实现取 `BIG_STRIDE = 0x7FFFFFFF`，于是差值最大为 `INT32_MAX`，不会出现 `+2^31` 的溢出歧义；比较函数用 `(int32_t)(a-b)` 就能得到正确的大小关系。

如果取 `BIG_STRIDE = 0xFFFFFFFF`，`PASS_MAX` 可能达到 `2^32-1`，两个 `stride` 的差可能超过 `INT32_MAX`，有符号差值会翻转，比较结果错误。因此不能取整个 32 位范围。

**4. 优先级边界。**

- `priority=0`：`lab6_set_priority` 已把 0 规范为 1，但 `stride_enqueue` 仍做一次兜底，防止其他路径直接写 0。
- `priority > BIG_STRIDE`：`BIG_STRIDE / priority == 0`，如果直接加 0，进程的 `stride` 永远不变，会一直占用 CPU。`stride_pass()` 把 0 提升为 1，保证每次至少前进一个单位；此时高优先级的“额外份额”被 1 这个最小步长截断，这是整数粒度的合理上限。
- `priority` 极大时，`pass=1`，进程每次被选中只前进 1，实际会获得非常高的份额；这符合“优先级越高份额越大”的语义，但会让低优先级进程等待更久，实际系统需要限制优先级范围或配合 aging。

**5. 回绕后的比较示例。** 假设 32 位下 `a=0x00000005`，`b=0xFFFFFFF0`。直接无符号比较会认为 `a < b`；但 `(int32_t)(a-b) = (int32_t)0x00000015 = 21 > 0`，说明 `a` 在理论时间上更大，应该让 `b` 先运行。这正是 Stride 在回绕后仍能正确调度的原因。

#### 为什么长期时间片数与优先级成正比

设进程 i 的优先级为 `p_i`，第 k 次被选中后 `stride_i = n_i * (BIG_STRIDE / p_i)`（忽略初始值和整除误差），其中 `n_i` 是它被选中的次数。Stride 每次选择当前 `stride` 最小的进程，因此任意时刻：

```text
max_i stride_i - min_j stride_j <= PASS_MAX <= BIG_STRIDE
```

把 `stride_i` 的表达式代入，得到：

```text
| n_i * BIG_STRIDE / p_i - n_j * BIG_STRIDE / p_j | <= BIG_STRIDE
```

两边除以 `BIG_STRIDE`：

```text
| n_i / p_i - n_j / p_j | <= 1
```

也就是说，所有进程的 `n_i / p_i` 彼此最多相差 1 个“单位”。当总调度次数 N 足够大时，这个常数差距相对于 N 可以忽略，因此：

```text
n_i / p_i ≈ 常数  ⇒  n_i ∝ p_i
```

整数除法会带来每个时间片至多 1 个 `stride` 单位的截断误差，但在总调度次数 N 足够大时，这部分常数误差相对于 N 可以忽略，因此比例关系仍然成立。

直观理解：`stride` 是“已经获得的服务量”，`pass` 是“每获得一个时间片需要支付的代价”。高优先级进程的 `pass` 小，支付同样的 `stride` 可以换取更多时间片；调度器总是选择“欠账最多（stride 最小）”的进程，所以长期来看每个进程的 `stride` 会被拉平，而 `stride` 与 `n_i/p_i` 成正比，于是 `n_i` 与 `p_i` 成正比。

`priority.c` 中五个子进程优先级为 1..5，父进程优先级 6 但主要在 `wait`，因此五个子进程的 CPU 份额应约为 `1:2:3:4:5`；归一化到最低优先级后，`sched result` 约为 `1 1 2 2 3`（受 2 秒墙钟、启动顺序和整数误差影响，允许一定波动）。

#### 实现迭代过程与本机确定性验证

1. **第一版比较函数**：如果直接写 `return p->lab6_stride - q->lab6_stride;`，在没有回绕时看似正确，但 `skew_heap_merge` 只认 `-1`，返回任意正负差值可能让堆序不稳定；同时直接无符号比较在回绕后错误。改为 `(int32_t)` 差值并归一化为 -1/0/1。
2. **第一版步长**：如果直接写 `BIG_STRIDE / proc->lab6_priority`，`priority=0` 会除零，`priority > BIG_STRIDE` 会得到 0 步长。增加 `stride_pass()`，统一处理 0 优先级和 0 步长。
3. **第一版入队**：如果把 `stride` 在 `enqueue` 中重置为 0，进程每次重新入队都会“重新开始”，长期份额不再按优先级累积。改为只在 `alloc_proc` 中初始化 0，`enqueue` 保留已有 `stride`，只重置时间片。
4. **框架切换**：只实现 `stride_sched_class` 但不在 `sched_init` 中选择，系统仍运行 RR，`priority.c` 的 `sched result` 仍是 `1 1 1 1 1`。按指导书要求把默认类切换为 Stride，并增加 `LAB6_RR` 覆盖，保证 B 的 RR 证据仍可复现。
5. **确定性回放**：由于当前会话没有 RISC-V 工具链/QEMU，先用宿主机 C 编译器把真实的 `default_sched_stride.c` 与仓库中的斜堆接口一起编译，构造 5 个优先级 1..5 的进程，连续调度 100000 次，统计每个进程被选中的次数。结果如下（实际运行输出）：

```text
priority  counts   share/priority
   1        6667      100.00%
   2       13333      99.99%
   3       20000      100.00%
   4       26667      100.00%
   5       33333      99.99%
wrap-around comparison PASS
stride logic PASS
```

该回放验证了：优先级份额严格接近 1:2:3:4:5；`priority=0` 不除零；`time_slice=1` 的 tick 能置 `need_resched`；`0x00000005` 与 `0xFFFFFFF0` 的回绕比较正确。最终 QEMU 的 `priority.c` 截图见 5.3 节。

***

### 扩展练习：Challenge 1——其他基本调度算法

**负责人：** 2410721-何熹淳。

#### 实现内容

在 `kern/schedule/basic_sched.c` 中实现三种策略，均通过已有的 `sched_class` 接口接入：

| 策略 | 选择与抢占规则 | 适用场景与代价 |
| --- | --- | --- |
| FIFO | 队尾入队、队首运行；`proc_tick` 不抢占，阻塞/退出/主动 `yield` 才交 CPU | 实现简单，适合批处理；长任务会阻塞短任务，交互响应差 |
| SJF | 按 `lab6_burst_estimate` 升序排队，等长时保持到达顺序；非抢占 | 已知 CPU burst 的批作业可降低平均等待；依赖预测，持续短作业可能使长作业饥饿 |
| 时间片递增 | FIFO 轮转，初始 q，只有耗尽时间片后才翻倍，最大 8q；未耗尽则保留余量 | 长作业减少调度次数，但大时间片增加其他作业等待；它是本次明确选用的递增规则，并非唯一标准算法 |

SJF 的输入来自 PCB 的 `lab6_burst_estimate` 字段；普通用户程序没有提供预测时，0 被视为“未知”，按同等最大估计排队，退化为 FIFO。没有把 PID、priority 或实际运行时间冒充“可提前获知的运行时间”。

#### 定量测试设计

`basic_sched_test.c` 在 QEMU 内核中直接调用四个真实策略的五个回调，用相同的单 CPU 工作负载回放。一个模拟 tick 等于一个 CPU 服务单位，切换开销设为零；这是调度策略测试，不是实际应用的墙钟性能测量。

三组负载：

- mixed：到达时间 `[0,0,0]`，服务时间 `[8,4,2]`；
- arrivals：到达时间 `[0,1,3,6]`，服务时间 `[12,2,4,1]`；
- cpu-heavy：到达时间 `[0,0,0]`，服务时间 `[20,20,20]`。

指标定义：

- 响应时间 = 首次运行时间 - 到达时间；
- 周转时间 = 完成时间 - 到达时间；
- 等待时间 = 周转时间 - CPU 服务时间（本测试无 I/O 阻塞）；
- 调度次数 = 策略回调实际选择进程的次数。

#### 定量结果

| 负载 | 策略 | 平均等待 | 平均响应 | 平均周转 | 调度次数 |
| --- | --- | ---: | ---: | ---: | ---: |
| mixed | RR | 5.33 | 2.00 | 10.00 | 7 |
| mixed | FIFO | 6.67 | 6.67 | 11.33 | 3 |
| mixed | SJF | 2.67 | 2.67 | 7.33 | 3 |
| mixed | 递增 | 6.00 | 2.00 | 10.67 | 6 |
| arrivals | RR | 4.50 | 2.00 | 9.25 | 10 |
| arrivals | FIFO | 8.50 | 8.50 | 13.25 | 4 |
| arrivals | SJF | 7.50 | 7.50 | 12.25 | 4 |
| arrivals | 递增 | 5.50 | 2.50 | 10.25 | 7 |
| cpu-heavy | RR | 38.00 | 2.00 | 58.00 | 30 |
| cpu-heavy | FIFO | 20.00 | 20.00 | 40.00 | 3 |
| cpu-heavy | SJF | 20.00 | 20.00 | 40.00 | 3 |
| cpu-heavy | 递增 | 34.00 | 2.00 | 54.00 | 12 |

数据来自 `evidence/member-b/rr-qemu.log`；`check-member-b.py` 校验了全部逐作业公式、12 组汇总，并用 mixed 的手算结果校验四种算法。

**结果解释：**

- RR 让所有任务更快首次获得 CPU（mixed/arrivals 响应时间 2.00），但切换次数最多；
- FIFO/SJF 在等长批任务（cpu-heavy）上平均完成更早，但后来者的首次响应更慢；
- SJF 在 mixed 上平均等待最低（2.67），因为短作业 2、4 先于 8 运行；但它是非抢占的，arrivals 中已经运行的长作业不能被抢占，所以仍有明显等待；
- 时间片递增减少了调度次数（cpu-heavy 从 RR 的 30 次降到 12 次），但本例没有计切换成本，不能直接把“调度次数下降”写成“真实吞吐提升”；
- FIFO/SJF 在普通 `priority.c` 上出现 `sched result: 1 0 0 0 0`，是因为第一个子进程占满 2 秒，后续子进程启动时已经超过 `MAX_TIME`，立即退出；这不是 bug，而是非抢占策略饥饿风险的直接体现，报告中如实保留。

#### 构建与复现命令

在 WSL 中进入 `code/lab6`：

```bash
# 默认最终构建（C 合入后为 Stride）
make clean && make -j2
make qemu

# 复现 RR
make clean && make -j2 DEFS+=-DLAB6_RR
make qemu

# Challenge 1 各策略（切换前必须 clean，避免旧目标文件沿用宏）
make clean && make -j2 DEFS+=-DLAB6_FIFO
make clean && make -j2 DEFS+=-DLAB6_SJF
make clean && make -j2 DEFS+=-DLAB6_GROWING

# 一键验证、保存日志
bash tools/verify-member-b.sh
```

> 注意：`LAB6_B_TEST` 是可选内核测试开关，正常构建不会运行测试；不要同时指定多个策略宏。

***
## 五、测试与验证

### 5.1 模块一：框架与前置整合

成员 A 的证据位于 `report/evidence/member-a/`：

| 检查 | 结果 |
| --- | --- |
| 交叉编译当前源码 | 编译推进到内核链接；B/C 合入后符号完整 |
| 临时副本构建 | 完成内核链接和镜像生成，用于隔离验证框架 |
| 框架初始化 | QEMU 输出 `[A] framework init PASS` |
| 用户时钟节拍 | QEMU 输出 `[A] tick reached policy and requested reschedule PASS` |
| 用户进程运行及回收 | `priority` 开始运行，设置并打印优先级，父进程完成等待，输出 `init check memory pass.` |

![图 1 成员 A 隔离验证的终端输出](evidence/member-a/verify-terminal-1.png)

图 1 中时钟回调触发重新调度检查通过，子进程退出后的内存检查通过，脚本退出码为 0。

### 5.2 模块二：RR 与 Challenge 1

成员 B 的证据位于 `report/evidence/member-b/`：

| 文件 | 内容 |
| --- | --- |
| `rr-build.log` | RR 默认构建日志 |
| `rr-qemu.log` | RR 的 QEMU 运行、`[B RR invariants] PASS`、`[B Challenge1] PASS` 和 `priority` 输出 |
| `FIFO-build.log` / `FIFO-qemu.log` | FIFO 构建与运行 |
| `SJF-build.log` / `SJF-qemu.log` | SJF 构建与运行 |
| `GROWING-build.log` / `GROWING-qemu.log` | 时间片递增构建与运行 |
| `rr-grade.log` | C 合入前的原始 `make grade` 日志（因缺少 `stride_sched_class` 链接失败） |
| `metrics-check.log` | 12 组指标与逐作业公式校验 |
| `check-member-b.py` / `verify-member-b.sh` | 自动校验与一键复现脚本 |

RR 的 QEMU 结果见 4 节：五个子进程 `acc` 约 41 万–43 万，`sched result: 1 1 1 1 1`，说明 RR 下优先级不改变份额。Challenge 1 的 12 组指标见上一节表格。

Challenge 1 的三种策略在 `priority.c` 上的 QEMU 观察如下。FIFO 和 SJF 都是非抢占的，第一个子进程会占满 2 秒，后续子进程启动时已经超过 `MAX_TIME`，因此立即退出，出现 `sched result: 1 0 0 0 0`；这正是非抢占策略的饥饿现象，不是失败。Growing 的时间片逐步增大，但仍会在进程间轮转，所以结果接近平均分配。

![图 2 FIFO 调度下 priority 的 QEMU 输出](evidence/member-c/lab6_fifo.png)

图 2：FIFO 的 `sched result: 1 0 0 0 0`，后续进程被饥饿。

![图 3 SJF 调度下 priority 的 QEMU 输出](evidence/member-c/lab6_sjf.png)

图 3：SJF 同样是非抢占的，出现 `1 0 0 0 0`。

![图 4 Growing 调度下 priority 的 QEMU 输出](evidence/member-c/lab6_growing.png)

图 4：Growing 的 `sched result: 1 1 1 1 1`，说明时间片递增没有破坏轮转。

### 5.3 模块三：Stride

成员 C 的证据位于 `report/evidence/member-c/`：`stride-host-test.log`以及本机 QEMU/评分截图 `lab6_boot.png`、`lab6_stride_priority.png`、`lab6_grade.png`。验证分两层：

**第一层：宿主机确定性回放（已执行）。** 把真实的 `default_sched_stride.c` 与仓库中的斜堆接口一起编译，构造 5 个优先级 1..5 的进程，连续调度 100000 次，统计每个进程被选中的次数：

```text
priority  counts   share/priority
   1        6667      100.00%
   2       13333      99.99%
   3       20000      100.00%
   4       26667      100.00%
   5       33333      99.99%
wrap-around comparison PASS
stride logic PASS
```

结论：

- 5 个进程的选中次数比例约为 1:2:3:4:5，归一化后每个优先级的“份额/优先级”都接近 100%，说明 `pass=BIG_STRIDE/priority` 的比例关系成立；
- `0x00000005` 与 `0xFFFFFFF0` 的回绕比较通过，说明有符号差值比较有效；
- `priority=0` 不除零，`time_slice=1` 的 tick 能把时间片减到 0 并置 `need_resched`。

**第二层：QEMU `priority.c`。** 在安装 RISC-V 工具链的 WSL 中执行：

```bash
cd code/lab6
make clean
make -j2
timeout 30 qemu-system-riscv64 -machine virt -nographic -bios default -kernel bin/ucore.img \
  | tee ../../report/evidence/member-c/stride-priority.log
```

应观察到：

```text
sched class: stride_scheduler
set priority to 6
main: fork ok,now need to wait pids.
set priority to 5
set priority to 4
set priority to 3
set priority to 2
set priority to 1
...
main: wait pids over
sched result: 1 1 2 2 3
all user-mode processes have quit.
init check memory pass.
```

![图 5 QEMU 启动与内存初始化](evidence/member-c/lab6_boot.png)

图 5：QEMU/OpenSBI 启动、DTB 解析和物理内存初始化正常。

![图 6 Stride 调度下 priority 的 QEMU 输出](evidence/member-c/lab6_stride_priority.png)

图 6：`sched class: stride_scheduler`，`sched result: 1 1 2 2 3`，说明优先级 1..5 的子进程获得的份额依次增大；最后打印 `init check memory pass.` 后主动 panic 停机，是收尾逻辑，不是调度失败。

`sched result` 的理论值来自五个子进程优先级 1..5；实际值会受 2 秒墙钟、启动顺序和模拟器抖动影响，但应明显呈现“高优先级份额更大”的趋势，而不是 RR 的 `1 1 1 1 1`。截图已保存为 `report/evidence/member-c/lab6_stride_priority.png`。

### 5.4 `make grade` 输出与最终验收

**C 合入前的历史输出（B 的 `rr-grade.log`）：**

```text
undefined reference to `stride_sched_class'
gmake build-priority failed
make: *** [Makefile:272: grade] Error 1
```

这说明评分脚本没有被修改或跳过，只是整组链接缺少 C 的 Stride 符号。

**C 合入后，`make grade` 的实际输出：**

```text
priority: (3.1s)
  -check result: RR Scheduler: OK
  -Stride Scheduler: OK
  -check output: OK
Total Score: 60/60
```

实际截图见图 7。

对应的 QEMU/verbose 关键行：

```text
[Test RR Scheduler] PASS
[Test Stride Scheduler] PASS
kernel_execve: pid = 2, name = "priority".
main: fork ok,now need to wait pids.
set priority to 5
set priority to 4
set priority to 3
set priority to 2
set priority to 1
...
all user-mode processes have quit.
init check memory pass.
```

![图 7 make grade 60/60 的实际输出](evidence/member-c/lab6_grade.png)

图 7：`make grade` 最终得分 `Total Score: 60/60`，RR 和 Stride 两个自测均通过，QEMU 输出检查也通过。

**评分路径修复说明：** 联调时发现 `interrupt_handler()` 仍调用了 Lab3 的 `print_ticks()`；该函数在 `DEBUG_GRADE` 下第 100 个 tick 会执行 `panic("EOT: kernel seems ok.")`，而 `priority.c` 需要运行约 2 秒（约 200 个 tick），因此会在用户进程退出前提前结束。已移除该调用，仅保留 `++ticks` 和 `sched_class_proc_tick(current)`，使评分脚本能运行到 `init check memory pass.`。这不是调度算法本身的错误，而是从 Lab3 继承的调试路径与 Lab6 评分时长不匹配。

**编译 warning 说明：** `user/testbss.c:29` 的 `array subscript ... above array bounds` 是课程测试程序故意越界访问 BSS，用于验证缺页/BSS 处理，不属于 Lab6 调度实现；该 warning 不影响内核链接、QEMU 运行或 `make grade` 的 60/60，不需要修改。

**最终验收命令：**

```bash
cd code/lab6
make clean
make grade GRADE_ARGS=-v 2>&1 | tee ../../report/evidence/member-c/lab6_grade.log
```

实际截图已保存为 `report/evidence/member-c/lab6_grade.png`，其中包含 RR/Stride 两项 `OK`、`check output: OK` 和 `Total Score: 60/60`。若需要逐行查看 QEMU 输出，可使用上面的 `GRADE_ARGS=-v` 命令。

***

## 六、实验总结与收获

### 对操作系统的理解

| 实验知识点 | 对应 OS 原理知识点 | 联系与差异 |
| --- | --- | --- |
| `run_queue`、`proc_num`、`rq` | 就绪队列与进程状态 | 实验中就绪队列是一个具体结构体；OS 原理中它可以是多级队列、红黑树等。实验用链表/斜堆简化了真实系统的并发保护 |
| `struct sched_class` 五回调 | 调度策略与机制分离 | 实验用函数指针表实现策略切换；真实内核还会加入调度域、调度组、负载均衡和优先级继承 |
| 时钟 tick、`time_slice`、`need_resched` | 抢占式调度时机 | 实验中时钟中断只设置标志，真正切换在安全点；真实系统还要处理中断上下文、软中断和实时调度 |
| RR 队尾重入队 | 时间片轮转 | 实验的 RR 不考虑优先级和 I/O 行为；真实 RR 常与多级反馈队列结合 |
| Stride 的 `pass`/`stride` | 比例公平/加权公平 | Stride 用整数 `stride` 近似“虚拟时间”；Linux CFS 用 `vruntime` 和红黑树，思想相似但实现更复杂 |
| `priority.c` 的份额 | 优先级与 CPU 分配 | 实验中优先级是静态权重；真实系统还要处理优先级反转、老化、实时优先级和 CPU 亲和性 |
| `make grade`/QEMU 日志 | 可观测性与回归测试 | 实验用固定输出和评分脚本；真实系统需要性能计数器、trace、压力测试和故障注入 |

### OS 原理中很重要、但本实验没有对应上的知识点

1. **多核调度与负载均衡**：每核运行队列、跨核唤醒、IPI、负载迁移、CPU 亲和性、NUMA。
2. **实时调度**：EDF、RM、截止期保证、优先级反转与优先级继承。
3. **CFS/EEVDF 等现代公平调度**：`vruntime`、红黑树、调度周期、带宽控制。
4. **睡眠/唤醒与等待队列的细粒度同步**：本实验的 `wakeup_proc` 较简化，未覆盖等待队列、条件变量、超时唤醒。
5. **调度器并发保护**：本实验单核、关中断即可；真实系统需要 per-CPU 锁、原子操作、内存屏障和锁顺序。
6. **调度开销与性能分析**：上下文切换成本、cache/TLB 影响、调度延迟、吞吐量与公平性的权衡。
7. **安全与隔离**：调度侧信道、CPU 配额、cgroup 限制等。

### AI 协作开发的经验

1. **提示词要先给真实上下文**。`[RELY]` 里的结构体字段、宏和函数签名必须从工程中复制，不能凭记忆写“差不多”的版本；否则 AI 生成的代码会在编译或链接阶段暴露问题。
2. **把边界写进 `[SPECIFICATION]`**。空队列、重复入队、时间片为 0、`priority=0`、`stride` 回绕这些情况，如果不明确写出来，AI 很容易只实现“正常路径”。
3. **让 AI 改真实文件，而不是只输出片段**。要求“必须在项目中修改实际文件、保留原有代码、只在标记位置补全”，可以避免生成代码与工程脱节。
4. **编译和测试是最终裁判**。AI 生成后必须自己读一遍关键约束，再用 `make`、QEMU、`make grade` 和确定性回放验证；不能把“看起来对”当成“已经对”。
5. **保留失败日志**。B 的 `rr-grade.log` 因缺少 `stride_sched_class` 失败，这个失败反而证明了评分项没有被屏蔽，也明确了 C 的集成点；比伪造一个“全绿”日志更有价值。
6. **报告与提示词同步**。每次修改代码或发现提示词漏洞，都要回写 `prompt.md` 和报告，保证提交的提示词就是实际使用的规格，而不是事后编造的故事。

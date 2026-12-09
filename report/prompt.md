# Lab6 提示词与规格记录

## 成员 B：2410721 何熹淳（实际任务记录）

```text
[PROMPT]
在 A 已整合的 lab6 基线上完成 B 全部内容：RR 和 Challenge 1；不做 Challenge 2。
实现 FIFO、SJF、时间片递增策略，保存 RR 评分和 QEMU 输出，比较等待、响应、周转时间。

[RELY]
A 的 alloc_proc、时钟中断、schedule/调度类五回调接口和已有 Lab2–Lab5 能力。
C 独立实现 Stride；课程评分同时依赖 RR 和 Stride。

[GUARANTEE]
默认仍选 RR；三个策略通过显式构建宏选择。维护运行队列与剩余时间片不变量，
SJF 显式使用 burst 估计，未知估计退化为 FIFO。提供真实回调驱动的内核测试、
相同工作负载的三项指标与边界测试、真实用户进程运行、独立报告和原始日志。

[SPECIFICATION]
RR 入队在尾、选择在头；余片有效则保留，耗尽则重置；时钟归零发调度请求。
FIFO/SJF 非抢占，阻塞/退出/yield 可调度；SJF 同估计保持到达顺序。
递增从 q 开始，耗尽翻倍、8q 封顶，未耗尽保持余片。
量化测试采用单 CPU 模拟 tick、已知估计和零切换成本，不能冒充真实墙钟性能。
完整 make grade 的失败如由 C 的未实现符号引起，保留失败日志，不删除评分项。
前置启动/页表问题必须定位并验证修复，不跳过原内存自检。
```

小组成员：2411061-牛雨萱、2410721-何熹淳、2414166-滕鑫。以下按课程四段式整理本轮实际实施约束，详细实现与验证见 [实验报告](report.md)。

## 成员一：2414166 滕鑫

### 前置工作：恢复 Lab2–Lab5 的基础能力

```text
[PROMPT]
任务：在实际 Lab06 仓库补齐物理页、虚拟内存、Trap、系统调用、进程生命周期及进程切换的前置代码。
操作：以本组 Lab05 已完成的普通 fork 实现为参考，保留 Lab06 的新结构和调度入口。
输出：实际修改文件，保留既有作者标记，记录迁移范围和编译结果。

[RELY]
本组 Lab05 的 Best-Fit、get_pte、page_insert、copy_range、dup_mmap、switch_to、
TrapFrame、do_fork/do_execve/do_exit/do_wait；Lab06 已有的 sched_init、
wakeup_proc、调度类回调、SYS_gettime、SYS_lab6_set_priority 和用户 priority 程序。

[GUARANTEE]
交付普通页复制、ELF 装载、Trap 恢复、系统调用和进程切换的可编译实现。
补全 schedule() 的通用框架，保留 RR、Stride 的待实现文件和课程评分逻辑。

[SPECIFICATION]
前置条件：课程模板已有 Lab06 的 PCB 扩展字段、队列结构和调度类接口。
后置条件：旧的生命周期可经新框架创建、唤醒、切换、退出和回收；
用户系统调用保留两个新增编号及 Lab05 的参数验证。
分支：仅普通 fork 作为本实验前置基线；不迁移 Lab05 的可选 COW 和独立自检。
分支：队列非空调用调度类选择并出队；队列为空退回 idle；已阻塞或退出的 current 不重新入队。
约束：调度关键操作保留中断保护；不把 Lab05 扫描进程链表的策略带进 Lab06 的 schedule。
```

### 任务一：更新 alloc_proc

```text
[PROMPT]
任务：实际修改 kern/process/proc.c 标记的 alloc_proc 位置，初始化 Lab06 调度字段。
操作：保留 Lab05 的 PCB 初始化，保留 lab6 注释并用 2414166 替换 YOUR CODE。
输出：核对六个字段和可编译性。

[RELY]
alloc_proc(void)、struct proc_struct、kmalloc、list_init、skew_heap_init；
字段 rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority。

[GUARANTEE]
保留 static struct proc_struct *alloc_proc(void) 签名；初始化六个字段。

[SPECIFICATION]
前置条件：PCB 尚未发布，未加入运行队列。
后置条件：rq 为空，run_link 是独立节点，斜堆节点已初始化；
time_slice 和 stride 初值为 0，默认 priority 为 1。
分支：分配失败返回 NULL；分配成功保留原有状态、PID、页表、链表和现场初始化。
约束：只初始化，不在这里入队；时间片由实际调度类分配。
```

### 任务二：更新时间中断

```text
[PROMPT]
任务：实际修改 kern/trap/trap.c 的 interrupt_handler，接通调度器节拍。
操作：保留前置逻辑及非时钟中断路径，保留 lab6 标记并填入 2414166。
输出：验证时钟事件可持续、调度类回调能被调用。

[RELY]
IRQ_S_TIMER、clock_set_next_event、ticks、current、sched_class_proc_tick；
trap() 返回用户态前对 need_resched 的检查。

[GUARANTEE]
交付 void interrupt_handler(struct trapframe *tf)；通过通用接口转发调度节拍。

[SPECIFICATION]
前置条件：Trap 已保存现场，原因字段可用；启动早期 current 可能为空。
后置条件：时钟分支重设下次定时事件并累加 ticks；current 有效时将节拍交给调度框架。
分支：current 为空时仍维护时钟；其他中断保留前置处理路径。
约束：不在中断处理器内写死 RR 或 Stride，不直接切换进程。
```

### 任务三：调度框架理解

六项分析和流程图已写在 [实验报告](report.md)。编译和临时调度类用于核对代码路径，最终算法评分待整组验收。

## 成员二：Round Robin 与 Challenge 1

**负责人：** 待认领。以下由负责人补充实际提交给 AI 的提示词和迭代记录。

```text
[PROMPT]
待填：RR 的目标文件、操作范围、对外行为。
[RELY]
待填：实际结构、链表接口和现有契约。
[GUARANTEE]
待填：五个 RR 回调和 default_sched_class 的交付清单。
[SPECIFICATION]
待填：各接口前置条件、后置条件、边界分支和验收方法。
```

Challenge 1 的其他调度类及对比测试提示词待填写。

## 成员三：Stride Scheduling

**负责人：** 待认领。

```text
[PROMPT]
待填：Stride 实现和策略接入目标。
[RELY]
待填：斜堆、运行队列、优先级与时间片接口。
[GUARANTEE]
待填：比较器、五个回调和 stride_sched_class。
[SPECIFICATION]
待填：优先级、回绕、空队列及 priority 验证。
```

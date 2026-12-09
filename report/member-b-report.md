# Lab6 模块二与 Challenge 1

作者：何熹淳，2410721。范围为 RR、FIFO、SJF、时间片递增调度及统一验证；未实现 Challenge 2，也未代替成员 C 实现 Stride。

## 1. 调度接口与 RR

`default_sched.c` 实现 `default_sched_class` 的五个回调。初始化建立空的双向链表，进程数为零，设置默认时间片。入队追加到队尾，只有剩余时间片耗尽或不合法才重置；出队使用 `list_del_init` 并维护 `rq` 与 `proc_num`。选择函数返回队首，空队列返回 NULL。每个时钟 tick 减少当前进程的时间片，归零后置 `need_resched`，由公共调度框架完成实际切换。

调度器不直接切换寄存器或修改页表。`schedule` 负责将仍可运行的 current 重新入队、选取并移除 next；`proc_run` 与 `switch_to` 完成上下文切换。公共框架负责关中断保护，策略回调保持短小。idle 不加入正常运行队列。

## 2. Challenge 1 的三个策略

代码在 `kern/schedule/basic_sched.c`，均通过已有 `sched_class` 接口接入。

| 策略 | 选择与抢占规则 | 适用与代价 |
| --- | --- | --- |
| FIFO | 队尾入队、队首运行；tick 不抢占，阻塞/退出/主动 yield 才交 CPU | 实现简单、适合批处理；长任务阻塞短任务，交互响应差 |
| SJF | 按 `lab6_burst_estimate` 升序排队，等长时保持到达顺序；非抢占 | 已知 CPU burst 的批作业可降低平均等待；依赖预测，持续到达短作业可能使长作业饥饿 |
| 时间片递增 | FIFO 轮转，初始 q，只有耗尽时间片后才翻倍，最大 8q；未耗尽则保留余量 | 长作业可减少调度次数，但大时间片增加其他作业等待；它是本次明确选用的递增规则，并非自称唯一标准算法 |

SJF 的输入来自 PCB 的 CPU-burst 估计字段，本实验统一测试显式填入已知服务时间。普通用户程序没有提供预测时，0 被视为“未知”，按同等最大估计排队，退化为 FIFO。没有把 PID、priority 或本次实际耗时冒充可提前获知的运行时间，也未新增不必要的用户系统调用。两项新字段由 `alloc_proc` 既有的 `memset` 清零。

### 构建与运行

在 WSL 进入 `code/lab6`：

```bash
# 默认 RR
make clean && make -j2
make qemu
# 各策略切换前必须清理，避免旧目标文件沿用之前的宏
make clean && make -j2 DEFS+=-DLAB6_FIFO
make clean && make -j2 DEFS+=-DLAB6_SJF
make clean && make -j2 DEFS+=-DLAB6_GROWING
# 一键验证、保存日志，并恢复默认 RR 构建
bash tools/verify-member-b.sh
```

`LAB6_B_TEST` 为可选内核测试开关，正常构建不会运行测试。不要同时指定多个策略宏。

## 3. 统一量化测试

`basic_sched_test.c` 在 QEMU 内核中直接调用四个真实策略的五个回调，用相同的单 CPU 工作负载回放。一个模拟 tick 等于一个 CPU 服务单位，切换开销设为零；这是调度策略测试，不是实际应用的墙钟性能测量。SJF 的已知估计是理想输入条件，应与其他指标一起解释。

三组负载：mixed 的到达时间 `[0,0,0]`、服务时间 `[8,4,2]`；arrivals 为 `[0,1,3,6]`、`[12,2,4,1]`；cpu-heavy 为 `[0,0,0]`、`[20,20,20]`。量化比较的基础时间片为 2，递增上限为 16；正常内核的基础时间片仍为 `MAX_TIME_SLICE=5`。

响应时间＝首次运行－到达；周转时间＝完成－到达；本测试无 I/O 阻塞，因此等待时间＝周转－CPU 服务时间。队列按统一事件顺序处理，时间片末尾重入队，下一轮 tick 再加入新到达任务。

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

数据来自 `evidence/member-b/rr-qemu.log`。独立检查脚本 `check-member-b.py` 校验全部逐作业公式、12 组汇总，并用 mixed 的手算结果校验四种算法。RR 更快让全部任务首次获得 CPU；FIFO/SJF 在等长批任务上平均完成更早，但后来的任务首次响应更慢；递增减少调度次数，本例未计切换成本，因此不能直接把调度次数下降写成真实吞吐提升。非抢占 SJF 无法抢占已经运行的长作业，所以 arrivals 仍有明显等待。

## 4. 实际运行证据与评分边界

`rr-build.log`、`rr-qemu.log` 保存 RR 构建、断言测试和真实 `priority` 用户程序运行。`FIFO/SJF/GROWING-build.log` 与对应 `*-qemu.log` 记录每个宏选项的完整构建和用户进程退出回收验证。三种算法都通过 `init check memory pass.`；SJF 在未提供预测的普通 priority 程序上按 FIFO 行为运行。priority 的墙钟截止型负载用于功能/回收测试，不能拿其结果宣称 FIFO 或 SJF 满足 Stride 的比例公平性。

原始 `make grade` 已运行并保存到 `rr-grade.log`，其失败是课程测试同时引用了尚未实现的 `stride_sched_class`。B 的独立 RR 及 Challenge 1 测试通过，不代表整组 RR+Stride 的课程评分通过；C 合入后仍需原样运行整组 `make grade`。没有屏蔽 Stride 检查或伪造分数。

内核收尾的 `panic("init: all user processes have exited")` 是 A 已有的成功收尾路径；判断依据是其前面的用户程序输出和 `init check memory pass.`，不是把任意 panic 当通过。

## 5. 为本机实际运行修复的前置问题

1. `entry.S` 将入口放入独立 `.text.kern_entry`，链接脚本用 `KEEP` 先放该段，保证原始镜像从入口开始。
2. 开启 Sv39 前加入启动物理地址的临时恒等映射，保证切换页表到跳转高地址之间的指令可取。
3. `get_pte` 的非叶页表项清除 U 保留位，并把相应自检断言改成 Sv39 合法条件；保留完整 `check_boot_pgdir` 实际读写自检。
4. QEMU 使用 `-kernel` 通知 OpenSBI 负载地址；评分只改启动方式与可选详细日志参数，不改测试和计分标准。shell 文件固定 LF，避免 Windows CRLF 导致脚本解析失败。

这些改动通过实际启动和用户进程验证，需与 A/C 在最终合并时一并保留。

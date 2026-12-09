# Lab6 成员 B 交接

负责人：2410721 何熹淳。实现：RR、Challenge 1 的 FIFO/SJF/时间片递增。未实现 Challenge 2 和成员 C 的 Stride。

- 完整报告：`report/member-b-report.md`；总报告和 `report/prompt.md` 已补上 B 的部分。
- 代码：`code/lab6/kern/schedule/default_sched.c`、`basic_sched.c`、`basic_sched_test.c`；调度选择入口是 `sched.c` 的 `LAB6_FIFO/LAB6_SJF/LAB6_GROWING` 编译宏。
- 运行证据：`report/evidence/member-b/`，含构建日志、RR 原评分失败、四策略 QEMU 和 12 组量化结果。
- 复现：在 WSL 进入 `code/lab6`，运行 `bash tools/verify-member-b.sh`，脚本最后恢复默认 RR。
- 手动演示：`make qemu`；QEMU 退出键 `Ctrl+A` 然后 `X`。切换编译策略前执行 `make clean`。

当前组内待办：`default_sched_stride.c` 仍为空，课程评分同时引用 RR 和 Stride，因此 `make grade` 链接失败。C 合入后需重跑原始整组评分。本交付不把 B 的独立验证冒充整组评分通过。

启动兼容修复与 B 实现一起提交：`entry.S`、`tools/kernel.ld`、`pmm.c` 和 QEMU 参数。这些修复保证本机 OpenSBI/QEMU 能按合法 Sv39 页表运行完整内存自检、用户程序和调度测试，具体原因见独立报告第 5 节。组员更新 `lab6` 后请保留这些修复，再合入 Stride 并重跑整组评分。

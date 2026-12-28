# Lab7 验证记录

本目录保存 Lab7 在**当前 Windows 工作区**可以执行的静态/注入检查结果。

| 文件 | 内容 |
| --- | --- |
| `static-balance.log` | 对 `kern/**/*.c`、`kern/**/*.h` 去注释后的括号平衡检查，以及 Lab7 TODO 残留计数 |
| `inject-check.log` | 在临时副本运行 `tools/inject.py`，确认测试能注入 `check_sync()` 入口 |
| `symbol-check.log` | 检查 `cond_wait`、`cond_signal`、`phi_*_condvar`、`schedule`、`run_timer_list`、`do_sleep`、`SYS_sleep` 的定义/注册 |

## 尚未在当前工作区执行的部分

当前 Windows 工作区没有 `riscv64-unknown-elf-gcc` 和 `qemu-system-riscv64`，因此没有在这里生成构建日志或 QEMU 截图。请在课程 WSL 中执行：

```bash
cd code/lab7
make clean
make grade
```

预期评分输出：

```text
  - condition variable: PASS (50/50)
  - philosopher monitor: PASS (50/50)
Total Score: 100/100
```

## 注入检查说明

`tools/inject.py` 会在临时副本中：

1. 把 `tools/test_lab7.c`、`tools/test_lab7.h` 复制到 `kern/test/`；
2. 把 `kern/test` 加入 `Makefile` 的包含路径和源目录；
3. 在 `check_sync()` 入口插入 `test_lab7_condvar()` 和
   `test_lab7_philosopher(phi_test_condvar, phi_take_forks_condvar, phi_put_forks_condvar)`。

提交的源码树保持干净，不包含 `test_lab7` 注入标记；否则 `inject.py` 会拒绝执行。

# Lab7 验证记录

本目录保存 Lab7 的验证记录。

| 文件 | 内容 |
| --- | --- |
| `grade-100.log` | 2411061 在课程 WSL 中执行 `make grade` 的实际输出，必做部分 100/100 |
| `static-balance.log` | `kern/**/*.c`、`kern/**/*.h` 去注释后的括号平衡、TODO 残留和 Challenge 符号检查 |
| `inject-check.log` | 在临时副本运行 `tools/inject.py`，确认测试能注入 `check_sync()` 入口 |
| `symbol-check.log` | `cond_wait`、`cond_signal`、`phi_*_condvar`、`schedule`、`run_timer_list`、`do_sleep`、`SYS_sleep` 等符号检查 |
| `lab7_make_build.png` | `make` 重新编译内核和用户程序的构建截图 |
| `lab7_make_objcopy.png` | `ld bin/kernel` 与 `objcopy` 生成 `bin/ucore.img` 的截图 |
| `lab7_grade_clean_start.png` | `make clean` 后重新执行 `make grade` 的构建入口 |
| `lab7_grade_100.png` | `make grade` 必做部分 100/100 的终端截图 |
| `lab7_challenge_2of2.png` | `make challenge` 两项 Challenge 均 PASS、总分 2/2 的终端截图 |
| `lab7_qemu_run.png` | 普通 `make qemu` 运行结束截图，显示两版哲学家退出和 `init check memory pass.` |
| `qemu-run.log` | 普通 `make qemu` 的完整串口日志 |

## 必做评分

```bash
cd /mnt/e/OS/OSLab/code/lab7
make grade
```

实际结果：

```text
  - condition variable: PASS (50/50)
  - philosopher monitor: PASS (50/50)
Total Score: 100/100
```

## Challenge 验证

Challenge 1/2 代码位于 `kern/sync/probe.c`、`rcu.c`，通过 `-DLAB7_CHALLENGE` 接入，不影响默认
`make grade`。运行：

```bash
make challenge
# 等价于：
sh tools/challenge.sh
```

脚本会 clean、以 `-DLAB7_CHALLENGE` 构建、运行 QEMU 60 秒并 grep 两行 PASS。预期输出：

```text
  - Challenge 1 deadlock/reentrancy probe: PASS (1/2)
  - Challenge 2 simplified RCU: PASS (1/2)
Total Challenge Score: 2/2
```

## 注入检查说明

`tools/inject.py` 会在临时副本中：

1. 把 `tools/test_lab7.c`、`tools/test_lab7.h` 复制到 `kern/test/`；
2. 把 `kern/test` 加入 `Makefile` 的包含路径和源目录；
3. 在 `check_sync()` 入口插入 `test_lab7_condvar()` 和
   `test_lab7_philosopher(phi_test_condvar, phi_take_forks_condvar, phi_put_forks_condvar)`。

提交的源码树保持干净，不包含 `test_lab7` 注入标记；否则 `inject.py` 会拒绝执行。

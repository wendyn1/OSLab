# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab 8：文件系统 |
| **小组成员** | 2414166-滕鑫 |
| **完成日期** | 2026.12.28 |
| **实验代码** | [code/lab8/](../code/lab8/) |

### 小组分工

**练习/模块分工：**

| 成员 | 负责的练习/模块 | 交付内容 |
| --- | --- | --- |
| 2414166-滕鑫 | 前置整合与模块一 | 进程文件表、地址空间切换与 fork 回滚 |
| 2414166-滕鑫 | 模块二 | SFS 文件读写与边界测试 |
| 2414166-滕鑫 | 模块三 | ELF 加载、参数传递与 Shell 验证 |
| 2414166-滕鑫 | Challenge 1、2 | 管道与链接机制设计 |



***

## 一、实验目的

1. 跟踪 open 和 read 从文件描述符进入 VFS、inode、SFS 直至块设备的过程。
2. 实现 SFS 的对齐和非对齐读写，验证实际长度、文件尾和文件大小的变化。
3. 理解设备文件如何将终端输入输出接入通用文件接口。
4. 使 fork 后的子进程继承文件访问状态，在切换时使用自己的地址空间。
5. 从文件系统加载 ELF，建立用户栈并在 Shell 中执行程序。
6. 用四段式提示词明确接口和异常路径，再用自编程序和课程脚本核验。

[实验任务](http://oslab.mobisys.top/lab2026/_book/lab8/lab8_2_1_exercises.html) · [报告要求](http://oslab.mobisys.top/lab2026/_book/lab8/lab8_4_lab_requirement.html) · [提示词与规格记录](prompt.md)

***

## 二、实验环境

| 项目 | 本次实际环境 |
| --- | --- |
| 宿主环境 | Windows，WSL 2 Ubuntu |
| 交叉编译器 | RISC-V GNU 10.2.0，`riscv64-unknown-elf-gcc` |
| 模拟器 | `qemu-system-riscv64`，`virt` 机器，默认固件 |
| 构建入口 | [Makefile](../code/lab8/Makefile) |
| 评分入口 | `make grade` 调用 [inject.py](../code/lab8/tools/inject.py) 和 [grade.sh](../code/lab8/tools/grade.sh) |
| 代码管理 | |

**AI 工具使用情况：**

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 2414166-滕鑫 | Codex | GPT-6.3 | 代码整合、测试、规格与报告整理 |



***

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

从 Shell 输入 `hello` 后，内核要解决三个问题。进程通过哪个文件表找到程序，磁盘上的哪些字节对应程序段，以及返回用户态后 CPU 从哪个地址执行。三个问题分别由进程管理、VFS/SFS 和 ELF 加载器处理。

### 3.2 功能的逐步实现

按本版 `kern/init/init.c` 的实际顺序，`kern_init` 先初始化物理内存、陷阱、虚拟内存和调度器，再执行 `proc_init` 创建 idle 与 init，之后才初始化 IDE 和文件系统。此时 init 还没有运行。开启中断并进入 `cpu_idle` 后，调度器才让 init 设置 `disk0:` 为启动文件系统，创建执行 `user_main` 的线程，通过 `kernel_execve` 启动 sh。这样既能在挂载时访问当前进程，又能保证打开 sh 时磁盘已经就绪。

普通用户程序调用 open 时，系统调用层复制路径，`file_open` 分配描述符槽位，VFS 解析设备、工作目录和路径，最终将 inode 关联到文件对象。read 经 `sysfile_read → file_read → vop_read → sfs_read → sfs_io → sfs_io_nolock` 到达磁盘块。设备也通过 inode 暴露操作，终端输入由时钟中断轮询控制台并交给 stdin，输出经 stdout 到控制台。设备和普通文件可以共用描述符接口，但输入设备需要等待字符，普通文件需要解析块映射。

```text
启动    kern_init → proc_init → ide_init → fs_init → cpu_idle
首进程  init_main → user_main → kernel_execve → do_execve → load_icode
命令    sh → fork → exec → 读取 ELF → sret → umain → main
回收    exit → do_exit → 唤醒父进程 → do_wait → sh 再次读入命令
```

***

## 四、实验内容与实现

### 前置工作：Lab2–Lab7 代码整合

沿用本地 Lab 6 工程的页分配、页映射、陷阱恢复、上下文切换、进程等待与调度实现，按当前接口补回 Lab 7 管程和哲学家逻辑。条件等待先登记等待者，再把执行权交给紧急队列或入口等待者。signal 唤醒条件等待者后在 next 上等待，避免两方同时进入管程。时钟中断调用 `run_timer_list`，使定时唤醒和调度记账都能生效。

#### 最终提示词

##### A-1 前置整合：将 Lab2–Lab7 的必要实现接入 Lab8

```text
[PROMPT]
**任务**：在 code/lab8/ 补齐 kern/mm、kern/trap、kern/process、kern/schedule、
kern/sync、kern/syscall 和 user/libs 中缺失的前序代码，使内核能挂载 disk0 并启动 sh。
**操作要求**：在实际工程中修改文件。参照 Lab6 普通页复制和调度实现，按照 Lab8 新的文件接口适配。
保留课程自检、评分注入入口、文件系统初始化以及 copy_files、put_files、load_icode_read。
**输出要求**：使用下面的框架接口完成代码，记录编译问题和 QEMU 中真实观察到的输出。
[RELY]
struct proc_struct 的 mm、pgdir、tf、filesp 分别记录地址空间、页表物理地址、陷阱帧和文件表。
struct monitor 的 mutex、next、next_count、cv 用于入口与条件等待者之间的控制权移交。
可用接口：get_pte、page_insert、copy_range、dup_mmap、run_timer_list、dev_stdin_write、
files_create、files_count_inc、vfs_set_bootfs、copy_kargv、sysfile_open、sysfile_close。
[GUARANTEE]
保留现有头文件声明，关键衔接接口如下。
int do_execve(const char *name, int argc, const char **argv);
int sys_exec(const char *name, int64_t argc, const char **argv);
void schedule(void);
void cond_wait(condvar_t *cv);
void cond_signal(condvar_t *cv);
[SPECIFICATION]
## 前置整合
**Pre-Condition**：使用 Lab8 初始工程，内存、调度和陷阱接口以该版本头文件为准。
**Post-Condition**：内核自检通过，idle 和 init 可运行，用户进程可调用文件系统并执行其他程序。
  **Case 1（初始化）**：初始化物理页、页表和调度器，创建 idle 文件表并取得引用，待磁盘挂载后由 init 设置启动目录。
  **Case 2（中断与同步）**：时钟中断推进定时器并转发终端字符。管程内等待时释放执行权，唤醒时优先交还紧急队列。
  **Case 3（执行与退出）**：在释放旧地址空间前复制参数，执行成功时保留用户入口参数。退出时归还文件表，父进程等待并回收内核栈。
**Requirements**：不沿用嵌入式二进制 exec 接口，不改评分脚本。使用 make qemu 与 make grade 验证模块集成。
```

### 功能模块：**【功能模块一：进程文件表与地址空间的必要更新】**

#### 模块功能描述

[proc.c](../code/lab8/kern/process/proc.c) 中的三个更新点依次解决新进程的初始状态、运行时地址转换和子进程的文件继承。规格从 PCB 的生命周期出发，分别约束分配、切换和对外发布时的状态。

#### 最终提示词

##### A-2 更新 `alloc_proc`

```text
[PROMPT]
**任务**：在 code/lab8/kern/process/proc.c 中完成 1-1 初始化文件表指针，补齐 alloc_proc 的完整定义。
**操作要求**：直接修改工程，保留//lab8 function1-1 注释，将 YOUR CODE 换为 2414166，沿用前序实验实现与现有辅助函数。
**输出要求**：依据下列接口和规格编辑文件，编译并用 make grade 和 make qemu 验证，说明实际结果和失败原因。
[RELY]
struct proc_struct 相关字段：
    enum proc_state state; int pid; uintptr_t pgdir; struct files_struct *filesp;
    list_entry_t list_link, hash_link, run_link; struct run_queue *rq;
    int time_slice; skew_heap_entry_t lab6_run_pool; uint32_t lab6_stride, lab6_priority;
proc.h 中 struct proc_struct 含 filesp、pgdir、context、run_link 和 lab6_run_pool。使用 kmalloc、memset、list_init、skew_heap_init 和 boot_pgdir_pa。
[GUARANTEE]
static struct proc_struct *alloc_proc(void);
如需辅助函数，仅在本文件内用 static 定义。
[SPECIFICATION]
## alloc_proc
**Pre-Condition**：物理内存和内核堆已就绪，分配得到的字节没有初值保证。
**Post-Condition**：返回未发布的 PCB 或 NULL。
  **Case 1（分配失败）**：分配失败立即返回 NULL。
  **Case 2（初始化成功）**：成功时恢复 Lab 4–6 初始化，状态为 PROC_UNINIT，pid 为 -1，使用启动页表，链表自环，优先级为 1，显式置 proc->filesp = NULL。
**Requirements**：不调用 files_create，不增加引用，保留 idle 和普通子进程各自的初始化时机。
```

##### A-3 更新 `proc_run`

```text
[PROMPT]
**任务**：在 code/lab8/kern/process/proc.c 中完成 1-2 切换页表与上下文，补齐 proc_run 的完整定义。
**操作要求**：直接修改工程，保留//lab8 function1-2 注释，将 YOUR CODE 换为 2414166，沿用前序实验实现与现有辅助函数。
**输出要求**：依据下列接口和规格编辑文件，编译并用 make grade 和 make qemu 验证，说明实际结果和失败原因。
[RELY]
struct proc_struct *current;
void switch_to(struct context *from, struct context *to);
lsatp 接收物理地址并负责转换为根页号。local_intr_save 与 local_intr_restore 必须使用同一个 bool 变量。
current 指向运行进程，proc->pgdir 保存页表物理地址。使用 local_intr_save、local_intr_restore、lsatp、flush_tlb、switch_to。
[GUARANTEE]
void proc_run(struct proc_struct *proc);
如需辅助函数，仅在本文件内用 static 定义。
[SPECIFICATION]
## proc_run
**Pre-Condition**：目标 PCB 可运行，内核栈、context 和页表均已建立。
**Post-Condition**：运行进程与当前页表一致。
  **Case 1（目标为当前进程）**：目标等于 current 时直接返回。
  **Case 2（切换至另一进程）**：否则保存中断状态并关中断，记录 prev，更新 current，加载目标 pgdir，刷新 TLB，切换 prev 和 proc 的 context。
**Requirements**：原进程恢复执行后还原先前中断状态，不得无条件开中断。
```

##### A-4 更新 `do_fork`

```text
[PROMPT]
**任务**：在 code/lab8/kern/process/proc.c 中完成 1-3 创建子进程并继承文件表，补齐 do_fork 的完整定义。
**操作要求**：直接修改工程，保留//lab8 function1-3 注释，将 YOUR CODE 换为 2414166，沿用前序实验实现与现有辅助函数。
**输出要求**：依据下列接口和规格编辑文件，编译并用 make grade 和 make qemu 验证，说明实际结果和失败原因。
[RELY]
static int copy_files(uint32_t clone_flags, struct proc_struct *proc);
static void put_files(struct proc_struct *proc);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
static void copy_thread(struct proc_struct *proc, uintptr_t stack, struct trapframe *tf);
current->filesp 有效。框架提供 copy_files、put_files、setup_kstack、put_kstack、get_pid、hash_proc 和 set_links。前序实验提供 copy_mm、copy_thread、wakeup_proc。
[GUARANTEE]
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
如需辅助函数，仅在本文件内用 static 定义。
[SPECIFICATION]
## do_fork
**Pre-Condition**：tf 为父现场，stack 为用户栈地址或内核线程的零值。
**Post-Condition**：成功返回子 PID，失败返回负错误码且不发布残缺 PCB。
  **Case 1（资源申请）**：超出 MAX_PROCESS 拒绝创建。依次分配 PCB、内核栈，按 CLONE_FS 共享或复制文件表，再按 CLONE_VM 处理地址空间。
  **Case 2（发布子进程）**：复制现场并设置父指针，在关中断区间分配 PID、入哈希和亲属链、唤醒。子进程 a0 为零。
**Requirements**：copy_files 失败只回收栈和 PCB，copy_mm 失败先 put_files。不得重写已有的文件表辅助函数。
```

#### 实现思路与正确性分析

| 任务 | 规格如何确定 | 提示词强调的约束 |
|---|---|---|
| 1-1 | 从 PCB 分配成功和失败两条路径确定初值 | 保留 Lab 4–6 的上下文、亲属与调度状态，显式置 filesp 为空。idle 单独创建首张表 |
| 1-2 | 以恢复指令时的地址空间为检查点 | 同一进程直接返回。关中断后更新 current、写 satp、刷新 TLB、切换上下文，恢复时还原中断状态 |
| 1-3 | 按每一步已经取得的资源设计回滚 | 栈分配后调用 copy_files，再调用 copy_mm。文件表取得失败时跳过 put_files，地址空间失败时先归还文件表 |

`CLONE_FS` 决定是否共享同一个 files_struct。普通 fork 经 dup_files 建立独立槽位并保留打开对象的引用，子进程关闭自己的槽位后父进程仍可访问。地址空间由另一个标志 `CLONE_VM` 决定。创建成功才登记 PID、父子关系并唤醒。退出时 put_files 减少引用，最后一个使用者销毁文件表，父进程通过 wait 回收僵尸的 PCB 与内核栈。

这三种状态必须匹配同一个运行进程。系统调用按 current 查文件表，CPU 按 satp 解释用户缓冲区地址，而 TLB 可能缓存前一个进程的转换。若只切换寄存器，读取操作可能用正确的 fd 却写到另一进程的页面。关中断覆盖整个切换过程，可避免调度期间观察到这种中间状态。

#### 实现迭代过程

| 原有实现或限制 | 处理与核验 |
| --- | --- |
| Lab6 的 PCB 初始化只涵盖原有字段 | 补充 filesp 初值，在 idle 创建首张表，检查 sh 可以打开磁盘程序 |
| 原有 fork 的失败标签只管理栈和 PCB | 增加 fail_files，按取得资源的逆序清理。通过 fscheck 验证普通 fork 的描述符继承，分配失败路径通过代码检查 |

### 功能模块：**【功能模块二：SFS 文件读写】**

#### 模块功能描述

在 [sfs_inode.c](../code/lab8/kern/fs/sfs/sfs_inode.c) 补齐整个 `sfs_io_nolock`。上层传入字节偏移和请求长度，底层接口要求磁盘块号及块内偏移。实现负责转换单位并回报实际完成量。

#### 最终提示词

##### A-5 实现 SFS 文件读写 `sfs_io_nolock`

```text
[PROMPT]
**任务**：在 code/lab8/kern/fs/sfs/sfs_inode.c 中完成 2 SFS 文件读写，补齐 sfs_io_nolock 的完整定义。
**操作要求**：直接修改工程，保留//lab8 function2 注释，将 YOUR CODE 换为 2414166，沿用前序实验实现与现有辅助函数。
**输出要求**：依据下列接口和规格编辑文件，编译并用 make grade 和 make qemu 验证，说明实际结果和失败原因。
[RELY]
SFS_BLKSIZE = PGSIZE，SFS_MAX_FILE_SIZE = 128 MiB。
int sfs_rbuf(struct sfs_fs *sfs, void *buf, size_t len, uint32_t blkno, off_t offset);
int sfs_rblock(struct sfs_fs *sfs, void *buf, uint32_t blkno, uint32_t nblks);
写接口参数与对应的读接口一致。块映射返回错误码，磁盘块号由输出指针返回。
sfs.h 提供 SFS_BLKSIZE、SFS_MAX_FILE_SIZE，sin->din 记录 size。sfs_bmap_load_nolock 映射逻辑块，sfs_rbuf/wbuf 访问块内片段，sfs_rblock/wblock 访问整块。
[GUARANTEE]
static int sfs_io_nolock(struct sfs_fs *sfs, struct sfs_inode *sin, void *buf, off_t offset, size_t *alenp, bool write);
如需辅助函数，仅在本文件内用 static 定义。
[SPECIFICATION]
## sfs_io_nolock
**Pre-Condition**：上层已锁定 inode，buf 可访问，*alenp 是请求字节数。
**Post-Condition**：返回零或底层错误，所有路径写回实际成功的长度。
  **Case 1（边界检查）**：拒绝负偏移和越界起点，处理零长度，先按剩余容量截短以避免加法溢出，读到 EOF 返回零字节。
  **Case 2（分块传输）**：按首块、完整块、尾块顺序逐块映射。每次取块内剩余量与请求剩余量的较小值，整块才调用块接口。
**Requirements**：定义完整函数及 out 收尾。出错停止，保留成功前缀。只有写入非空且扩展文件时更新 size 和 dirty。禁止重复加锁。
```

#### 实现思路与正确性分析

任务 2 的规格以成功传输字节数为不变量。进入函数先保存请求长度并清空输出长度，拒绝负偏移及越界起点。读以文件大小为上界，写以 SFS_MAX_FILE_SIZE 为上界。先比较剩余容量再相加，避免超长请求引发整数回绕。

每轮取当前位置对 4096 的余数，传输量为块内剩余长度与请求剩余长度的较小值。以从偏移 13 访问到 9000 为例，逻辑区间依次是 4083、4096、808 字节。系统调用层也会按 4096 字节拆分请求，因此实际底层调用可能进一步切分。只有块对齐且长度为整块时调用 rblock/wblock，其他片段用 rbuf/wbuf。每个逻辑块都经 bmap 映射，即使逻辑相邻，物理块也可能分散。

提示词要求共用一套边界和出错处理，仅用函数指针选择方向。每次成功才增加 done。若中途失败，out 返回底层错误并回填成功前缀。只有实际写入超出旧文件尾时才扩大 size 并标记 dirty。上层 sfs_io 已负责 inode 锁和 iobuf 推进，重复加锁可能自锁。

#### 实现迭代过程

| 实际发现 | 处理与核验 |
| --- | --- |
| 官方 canary 只读取文件开头的 208 字节，无法验证写入和文件增长 | 增加 fscheck，检查 9000 字节写入、短读、EOF 与 fstat |
| 首次运行时打开 scratch8 失败 | 先准备镜像源目录和专用文件，再构建镜像，重新测试通过 |

### 功能模块：**【功能模块三：基于文件系统的用户程序加载与执行】**

#### 模块功能描述

将前序实验从内存读取程序的方式改为按 fd 定位读取。提示词分别规定文件中的字节范围、虚拟内存中的范围和用户入口的寄存器状态，避免将三种地址或长度混用。

#### 最终提示词

##### A-6 实现 ELF 加载 `load_icode`

```text
[PROMPT]
**任务**：在 code/lab8/kern/process/proc.c 中完成 3 从文件装载 ELF，补齐 load_icode 的完整定义。
**操作要求**：直接修改工程，保留//lab8 function3 注释，将 YOUR CODE 换为 2414166，沿用前序实验实现与现有辅助函数。
**输出要求**：依据下列接口和规格编辑文件，编译并用 make grade 和 make qemu 验证，说明实际结果和失败原因。
[RELY]
static int load_icode_read(int fd, void *buf, size_t len, off_t offset);
struct proghdr 中 p_offset、p_va、p_filesz、p_memsz 为 uint64_t，p_flags 为 uint32_t。
EXEC_MAX_ARG_NUM = 32，EXEC_MAX_ARG_LEN = 4095，USTACKSIZE = 256 * PGSIZE。
libs/elf.h 定义 elfhdr、proghdr、ELF_PT_LOAD 与 ELF_PF_R/W/X。使用 load_icode_read、mm_create、setup_pgdir、mm_map、pgdir_alloc_page、page2kva、lsatp、flush_tlb。user/libs/initcode.S 直接调用 umain。
[GUARANTEE]
static int load_icode(int fd, int argc, char **kargv);
如需辅助函数，仅在本文件内用 static 定义。
[SPECIFICATION]
## load_icode
**Pre-Condition**：旧 mm 已解除，fd 可读，kargv 是经过长度和数量检查的内核副本，current->tf 有效。
**Post-Condition**：成功返回 0，建立用户地址空间与返回现场。失败返回错误码并撤销临时资源。
  **Case 1（段装载）**：校验魔数、程序头和段范围，逐个映射可加载段，按权限建页。整页先清零，仅将文件区间与该页的交集读入正确偏移，覆盖非对齐和纯 BSS。
  **Case 2（用户现场）**：在 USTACKTOP 下映射 USTACKSIZE，预分配可用栈页。计算 16 字节对齐的 sp，切换新页表后写 argc、argv、NULL 和字符串，设置 a0、a1、sp、epc 和用户态 sstatus。
**Requirements**：验证入口落在可执行段内。所有可能失败的分配和读取在发布 mm 前完成。失败按阶段调用 exit_mmap、put_pgdir、mm_destroy。调用方关闭 fd，系统调用分发不得覆盖成功 exec 的 a0。
```

#### 实现思路与正确性分析

任务 3 的规格以地址空间何时可以发布为界。do_execve 在旧地址空间仍有效时复制参数，保留标准输入输出，释放旧映射并打开 kargv[0]。load_icode 创建临时 mm 与页目录，通过 load_icode_read 定位并精确读取 ELF 头和程序头，校验魔数、程序头尺寸、段范围及可执行入口。

对 PT_LOAD，按 R/W/X 建立 VMA 与用户页权限。RISC-V 的可写叶页同时置读位。每页先清零，再计算页区间与 `[p_va, p_va + p_filesz)` 的交集。交集起点为 lo 时，从文件偏移 `p_offset + lo - p_va` 读入页内偏移 `lo - page_va`。这样非对齐首段不会错位，文件尾后的同页部分以及后续纯 BSS 页都保持零，直到 p_memsz 指定的段末。

栈 VMA 覆盖 USTACKTOP 以下的 USTACKSIZE，底部留保护页，其余预分配并清零。先计算从高向低排列的字符串地址，再为 argc、argv 和末尾空指针预留空间，将 sp 向下对齐至 16 字节。切换页表并刷新 TLB 后才写用户地址。initcode.S 直接调用 umain，所以还要将 argc、argv 放入 a0、a1。成功 exec 时分发器保留新的 a0。trapframe 的 epc 指向入口，清除 SPP 和 SIE，设置 SPIE，最终经 sret 进入用户态。

读失败、段格式错误或分配失败时，按创建进度撤销映射、释放页目录并销毁 mm。调用方统一关闭 ELF 描述符并释放参数副本。旧地址空间已经撤销后若加载失败，当前进程退出，不能再返回旧用户指令。

#### 实现迭代过程

| 接口变化 | 处理与核验 |
| --- | --- |
| 旧 exec 接受内存镜像，当前用户库传入 name、argc 和 argv | 同步更新系统调用两端，按 argv[0] 打开程序。用 hello 验证从 SFS 装载 |
| 系统调用返回值与入口参数共用 a0 | 成功 exec 跳过一般返回值回写。fscheck 校验 argc 为 2 且 argv[1] 为 scratch8 |

### 扩展练习：Challenge 1——UNIX 管道机制

参考 [Linux pipe(7)](https://man7.org/linux/man-pages/man7/pipe.7.html) 与 [Linux fs/pipe.c](https://github.com/torvalds/linux/blob/master/fs/pipe.c)。在 uCore 中可以让两个端点共用一条有界字节流。以下仅为设计。

```c
struct pipe_state {
    semaphore_t mutex;
    wait_queue_t readable, writable;
    size_t head, used;
    unsigned readers, writers, refs;
    unsigned char data[4096];
};
struct pipe_end {
    struct pipe_state *pipe;
    bool write_end;
    unsigned refs;
};
```

- `pipe(int fd[2])` 分配共享对象和两个端点，预留两个文件槽，成功后一次公布读端和写端。任一分配或回写失败都撤销已取得的槽和引用。fork 与 dup 增加端点引用，只有端点最后一次关闭才减少对应方向的计数。
- `read` 在锁内检查 used。空且仍有写者时等待，空且无写者时返回 EOF。读出后移动 head 并唤醒写者。缓冲区仍有数据时先读完，即使所有写者都已关闭。
- `write` 在尾部 `(head + used) % 4096` 写入。无读者时返回断管错误。定义本设计的 PIPE_BUF 为 4096，小写入等到可用空间足够再整体写入，大写入分批推进，可返回已写长度。写完唤醒读者。管道不支持 seek。
- 检查条件和加入等待队列在同一临界区完成，先登记睡眠状态再释放互斥量并调度，醒来后重新加锁循环检查。关闭最后一个端点时唤醒对侧所有等待者。阻塞操作持有对象引用，直到两个端点及在途操作都释放才销毁，避免关闭与唤醒并发导致悬空引用。

### 扩展练习：Challenge 2——UNIX 软链接和硬链接机制

参考 [Linux symlink(7)](https://man7.org/linux/man-pages/man7/symlink.7.html)、[目录锁规则](https://docs.kernel.org/filesystems/directory-locking.html) 和 [Linux fs/namei.c](https://github.com/torvalds/linux/blob/master/fs/namei.c)。复用 SFS 目录项的 inode 编号与磁盘 inode 的 nlinks。为符号链接增加节点类型，以数据块存储目标路径，size 记录路径长度。以下为内存辅助结构，无需将锁写入磁盘。

```c
struct link_lookup {
    struct inode *base;
    unsigned followed;
    bool follow_last;
};
struct link_update {
    struct inode *parent;
    struct inode *target;
    uint32_t slot;
    uint16_t old_nlinks;
    bool entry_written;
};
```

- `link(old, new)` 要求同一文件系统、目标名称未占用、源不是目录且链接数未满。新目录项指向原 inode，并递增 nlinks。两个名字对同一内容的修改彼此可见。
- `symlink(target, path)` 分配独立 inode，先写目标字符串再发布目录项，允许目标尚不存在。`readlink` 读取路径本身。普通 open 跟随末项，lstat 和 unlink 不跟随末项。相对目标从链接所在目录开始，绝对目标从根开始，拼接尚未解析的后缀。超过 40 次解析返回循环错误，并限制路径总长度。
- `unlink(path)` 删除一个目录项并递减对应 inode 的 nlinks。删除符号链接不删除目标。硬链接数归零但尚有打开引用时推迟回收，最后一次关闭后再释放数据块和 inode。
- 简化实现可为每个 SFS 实例设置一把命名空间写锁。修改操作先取得该锁，再锁父目录、最后锁目标 inode，多个同级对象按 inode 编号排序并去重。查找在锁内取得引用后再放锁，避免并发删除。持锁复核名称、链接数和空槽，失败按 link_update 记录恢复旧值并释放新块。该回滚只处理运行时失败，要保证断电一致性还需日志事务。

***

## 五、测试与验证

### 5.1 模块一：前置整合与进程文件表

启动自检中观察到 `check_pgdir() succeeded!` 和 `check_vmm() succeeded.`。exit 的子进程退出后父进程能按 PID 等待回收。fscheck 额外验证了子进程可以使用继承的 fd，关闭后父进程仍能查询文件大小。

![forktest 和 yield 测试通过](evidence/fork-yield.png)

图 5-1　子进程依次输出编号 0 至 31，随后出现 `forktest pass.`。进程 40 在五次主动让出 CPU 后均恢复执行，最终输出 `yield pass.`。

### 5.2 模块二：SFS 边界测试

| 验证点 | 操作 | 实测结果 |
| --- | --- | --- |
| 扩展文件 | 分两次写入 13 和 8987 字节 | fstat 返回 9000 |
| 非对齐读取 | 从 13 开始请求 9000 字节 | 返回 8987，内容一致 |
| EOF | 再读 1 字节 | 返回 0 |
| 跨块读取 | 子进程从 4093 开始读 12 字节 | 与原缓冲区一致 |

### 5.3 模块三：QEMU 启动与 Shell 交互

在 WSL Ubuntu 中使用 riscv64-unknown-elf-gcc 和 qemu-system-riscv64。从干净的 `code/lab8/` 目录执行以下命令。scratch8 是可覆盖的空测试文件，测试会截断此文件。

```sh
mkdir -p disk0
touch disk0/scratch8
make qemu
```

进入 sh 后依次输入下列命令。以下摘录自 QEMU 终端，测试结束后由外部超时停止模拟器。

```text
vfs: mount disk0.
++ setup timer interrupts
kernel_execve: pid = 2, name = "sh".
user sh is running!!!
$ fscheck scratch8
fscheck pass. size=9000 offset=13 EOF=0 fork=ok
$ hello
Hello world!!.
I am process 5.
hello pass.
$ exit
I am the parent. Forking the child...
I am parent, fork a child pid 7
I am the parent, waiting now..
I am the child.
waitpid 7 ok.
exit pass.
```

[fscheck](../code/lab8/user/fscheck.c) 在 BSS 中检查零初值，先写 13 字节再写 8987 字节，读取时逐字节比较并检查 EOF。子进程从 4093 处跨块读 12 字节后关闭 fd，父进程等待后仍能通过 fstat 查询到 9000 字节。hello 验证独立 ELF 程序装载，exit 是会创建并等待子进程的测试程序，结束后仍能返回 Shell。

![挂载 disk0、启动 sh 并运行 hello 和 exit](evidence/qemu-shell.png)

图 5-2　另一次 QEMU 运行中，内核挂载 `disk0` 并启动 `sh`。终端输出 `hello pass.` 和 `waitpid 5 ok.`，表明父进程成功等待并回收子进程 5。

### 5.4 `make grade` 输出与最终验收

运行 `make grade`，课程脚本在临时副本注入测试，输出如下。

```text
  -sh execve:                                OK
  -user sh:                                  OK
  -SFS read path:                            OK
  -load_icode / sh runs hello:               OK
  -fork / wait / file table:                 OK
  -yield / scheduler:                        OK
  -no kernel failures:                       OK
Total Score: 100/100
```

![make grade 七项通过，得分 100/100](evidence/make-grade.png)

图 5-3　课程评分脚本的七项检查均显示 `OK`，总分为 **100/100**。



***

## 六、实验总结与收获

### 对操作系统的理解

| 原理 | 本实验中的对应与区别 |
|---|---|
| 文件系统抽象 | VFS 统一打开、读写、关闭的接口，SFS 通过 inode 和索引块实现具体布局。统一接口并不保证设备可随机定位 |
| 分配与寻址 | 位图记录块是否空闲，inode 中的直接和间接索引记录文件逻辑块去向。二者分别解决资源归属和地址转换 |
| 虚拟内存 | VMA 表达合法范围与访问意图，页表提供实际地址转换。这里预先分配程序页和栈页，未实现按需从 ELF 调页 |
| 并发和生命周期 | 互斥锁保证修改时的一致性，引用计数决定何时可以销毁对象。持有引用并不意味着可以并发修改同一元数据 |

### OS 原理中很重要、但本实验没有对应上的知识点

本次未实现的原理还包括断电后的日志回放、页缓存与后台回写、写时复制 fork、多核 TLB 一致性维护。比如创建目录项与修改链接数涉及多次写盘，内存锁只能控制并发顺序，无法独自保证掉电后两次写入同时生效。

### AI 协作开发的经验

最容易遗漏的约束出现在函数之间。例如，加载器已经把 argc 放进 a0，系统调用分发器却也用 a0 返回状态。只有把入口汇编、用户库和内核分发放在一起检查，才能明确成功 exec 的特殊返回规则。测试时也应把每个断言对应到具体规格。hello 能执行说明入口有效，带参数的 fscheck 才进一步检查参数个数、字符串和文件内容。

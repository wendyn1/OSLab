# Lab 8 提示词与规格记录

## 2414166 滕鑫

### A-1 前置整合：将 Lab2–Lab7 的必要实现接入 Lab8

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

### A-2 更新 `alloc_proc`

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

### A-3 更新 `proc_run`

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

### A-4 更新 `do_fork`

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

### A-5 实现 SFS 文件读写 `sfs_io_nolock`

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

### A-6 实现 ELF 加载 `load_icode`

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

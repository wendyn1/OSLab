#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <fs.h>
#include <vfs.h>
#include <sysfile.h>
/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);


// LAB4:填写你在lab4中实现的代码

// LAB5:填写你在lab5中实现的代码

// LAB6:填写你在lab6中实现的代码

//lab8 function1-1 2414166 update alloc_proc
static struct proc_struct *//返回PCB指针，失败为NULL
alloc_proc(void)//分配未发布的进程描述符
{
    struct proc_struct *proc = kmalloc(sizeof(*proc));//从内核堆按PCB实际大小取空间
    if (proc != NULL) {
        memset(proc, 0, sizeof(*proc));//初始化上下文和未设置的字段
        proc->filesp = NULL;
        proc->state = PROC_UNINIT;//尚未就绪，等待wakeup
        proc->pid = -1;//分配合法PID前的哨兵
        proc->pgdir = boot_pgdir_pa;//未建用户地址空间时使用启动页表物理地址
        list_init(&proc->list_link);//进程总表节点自环
        list_init(&proc->hash_link);//PID哈希节点独立初始化
        proc->rq = NULL;//尚未处于运行队列
        list_init(&proc->run_link);//自环才能通过RR的空节点检查
        proc->time_slice = 0;//首次入队由策略补片
        skew_heap_init(&proc->lab6_run_pool);//清空斜堆左右孩子和父链接
        proc->lab6_stride = 0;//初始累计步幅从0开始
        proc->lab6_priority = 1;//默认权重1，保证可以做除法
    }
    return proc;//把对象或失败空指针交给调用者
}




// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}

//lab8 function1-2 2414166 update proc_run
void proc_run(struct proc_struct *proc)
{
    if (proc == current) return;
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *prev = current;
    current = proc;
    lsatp(proc->pgdir);
    flush_tlb();
    switch_to(&prev->context, &proc->context);
    local_intr_restore(intr_flag);
}
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)//用合成现场启动内核线程
{
    struct trapframe tf;//在父栈临时构造陷阱帧
    memset(&tf, 0, sizeof(tf));//消除未指定寄存器的旧值
    tf.gpr.s0 = (uintptr_t)fn;//约定s0携带线程函数
    tf.gpr.s1 = (uintptr_t)arg;//s1携带函数入参
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;//返回S态，准备恢复中断，当前禁用
    tf.epc = (uintptr_t)kernel_thread_entry;//首次恢复跳入汇编包装入口
    return do_fork(clone_flags | CLONE_VM, 0, &tf);//复用fork，允许共享地址空间
}




// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}


// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

// copy_files&put_files function used by do_fork in LAB8
// copy the files_struct from current to proc
static int
copy_files(uint32_t clone_flags, struct proc_struct *proc)
{
    struct files_struct *filesp, *old_filesp = current->filesp;
    assert(old_filesp != NULL);

    if (clone_flags & CLONE_FS)
    {
        filesp = old_filesp;
        goto good_files_struct;
    }

    int ret = -E_NO_MEM;
    if ((filesp = files_create()) == NULL)
    {
        goto bad_files_struct;
    }

    if ((ret = dup_files(filesp, old_filesp)) != 0)
    {
        goto bad_dup_cleanup_fs;
    }

good_files_struct:
    files_count_inc(filesp);
    proc->filesp = filesp;
    return 0;

bad_dup_cleanup_fs:
    files_destroy(filesp);
bad_files_struct:
    return ret;
}

// decrease the ref_count of files, and if ref_count==0, then destroy files_struct
static void
put_files(struct proc_struct *proc)
{
    struct files_struct *filesp = proc->filesp;
    if (filesp != NULL)
    {
        if (files_count_dec(filesp) == 0)
        {
            files_destroy(filesp);
        }
    }
}

//lab8 function1-3 2414166 update do_fork
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *old = current->mm;
    if (old == NULL) return 0; // 内核线程继续共用内核页表。
    struct mm_struct *mm = old;
    int ret = 0;
    if (!(clone_flags & CLONE_VM)) {
        mm = mm_create();
        if (mm == NULL) return -E_NO_MEM;
        if ((ret = setup_pgdir(mm)) != 0) {
            mm_destroy(mm);
            return ret;
        }
        lock_mm(old);
        ret = dup_mmap(mm, old);
        unlock_mm(old);
        if (ret != 0) {
            // 子地址空间尚未发布，按映射、根表、描述结构逆序清理。
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
            return ret;
        }
    }
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    return 0;
}

/*`load_icode` 决定用户程序在内存里长什么样，
`sret` 决定 CPU 什么时候进入用户态执行它。
 exec 替换的是当前进程的程序映像，PID 不需要因为换程序而改变。*/
static void copy_thread(struct proc_struct *proc, uintptr_t stack,
                        struct trapframe *tf)
{
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE - sizeof(*tf));
    *proc->tf = *tf;
    proc->tf->gpr.a0 = 0; // 子进程从相同用户返回位置获得 fork 返回值零。
    proc->tf->gpr.sp = stack ? stack : (uintptr_t)proc->tf;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    if (nr_process >= MAX_PROCESS) return -E_NO_FREE_PROC;
    struct proc_struct *proc = alloc_proc();
    if (proc == NULL) return -E_NO_MEM;
    int ret = setup_kstack(proc);
    if (ret != 0) goto fail_proc;
    if ((ret = copy_files(clone_flags, proc)) != 0) goto fail_stack;
    if ((ret = copy_mm(clone_flags, proc)) != 0) goto fail_files;
    copy_thread(proc, stack, tf);
    proc->parent = current;
    bool intr_flag;
    local_intr_save(intr_flag);
    proc->pid = get_pid();
    hash_proc(proc);
    set_links(proc); // 同时维护进程列表、兄弟关系和全局数量。
    wakeup_proc(proc);
    local_intr_restore(intr_flag);
    return proc->pid;
fail_files:
    put_files(proc);
fail_stack:
    put_kstack(proc);
fail_proc:
    kfree(proc);
    return ret;
}

//yield 设置重新调度标志，给其他可运行进程机会。
int do_yield(void)
{
    current->need_resched = 1;
    return 0;
}
//kill 给目标进程设置退出请求，并在需要时唤醒它。目标进程按退出路径结束
int do_kill(int pid)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    if (proc == NULL || proc == idleproc || proc == initproc ||
        proc->state == PROC_ZOMBIE || (proc->flags & PF_EXITING)) {
        local_intr_restore(intr_flag);
        return -E_INVAL;
    }
    proc->flags |= PF_EXITING;
    if (proc->state == PROC_SLEEPING && (proc->wait_state & WT_INTERRUPTED)) {
        wakeup_proc(proc);
    }
    local_intr_restore(intr_flag);
    return 0;
}
/*exit 释放当前进程的用户地址空间、保存退出码，
把自己标为僵尸并唤醒父进程。
此时它还在用自己的内核栈，不能在这一步把栈也释放掉。*/
int do_exit(int error_code)
{
    if (current == idleproc || current == initproc) {
        panic("idle or init process cannot exit");
    }
    put_files(current);
    current->filesp = NULL;
    struct mm_struct *mm = current->mm;
    if (mm != NULL) {
        uintptr_t satp_value = ((uintptr_t)SATP_MODE_SV39 << 60) |
                               (boot_pgdir_pa >> RISCV_PGSHIFT);
        asm volatile("csrw satp, %0" :: "r"(satp_value) : "memory");
        flush_tlb();
        if (mm_count_dec(mm) == 0) {
            exit_mmap(mm);
            put_pgdir(mm);
            mm_destroy(mm);
        }
        current->mm = NULL;
        current->pgdir = boot_pgdir_pa;
    }
    bool intr_flag;
    local_intr_save(intr_flag);
    current->state = PROC_ZOMBIE;
    current->exit_code = error_code;
    if (current->parent != NULL && current->parent->wait_state == WT_CHILD) {
        wakeup_proc(current->parent);
    }
    while (current->cptr != NULL) {
        struct proc_struct *child = current->cptr;
        current->cptr = child->optr;
        if (current->cptr != NULL) current->cptr->yptr = NULL;
        child->parent = initproc;
        child->yptr = NULL;
        child->optr = initproc->cptr;
        if (child->optr != NULL) child->optr->yptr = child;
        initproc->cptr = child;
        if (child->state == PROC_ZOMBIE && initproc->wait_state == WT_CHILD) {
            wakeup_proc(initproc);
        }
    }
    local_intr_restore(intr_flag);
    schedule();
    panic("zombie process resumed");
}
//wait 由父进程执行。
// 如果子进程还没结束，就等待；
// 如果子进程已是僵尸，就取回退出码，最终释放子进程的内核栈和 PCB。
int do_wait(int pid, int *code_store)
{
    // 2411061：占位区外集成修复，负 PID 没有匹配子进程，与课程接口约定一致。
    if (pid < 0) return -E_BAD_PROC;
    if (code_store != NULL && current->mm != NULL &&
        !user_mem_check(current->mm, (uintptr_t)code_store, sizeof(int), 1)) {
        return -E_INVAL;
    }
repeat: ; // 2411061：C99 标签必须修饰语句，不能直接接变量声明。
    bool intr_flag;
    bool has_child = 0;
    struct proc_struct *proc = NULL;
    local_intr_save(intr_flag);
    if (pid != 0) {
        proc = find_proc(pid);
        if (proc == NULL || proc->parent != current) {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        has_child = 1;
    } else {
        for (proc = current->cptr; proc != NULL; proc = proc->optr) {
            has_child = 1;
            if (proc->state == PROC_ZOMBIE) break;
        }
    }
    if (!has_child) {
        local_intr_restore(intr_flag);
        return -E_BAD_PROC;
    }
    if (proc != NULL && proc->state == PROC_ZOMBIE) {
        int exit_code = proc->exit_code;
        unhash_proc(proc);
        remove_links(proc);
        local_intr_restore(intr_flag);
        // 回写退出码前由 copy_to_user 检查目标地址。
        if (code_store != NULL && !copy_to_user(current->mm, code_store,
                                               &exit_code, sizeof(exit_code))) {
            put_kstack(proc);
            kfree(proc);
            return -E_INVAL;
        }
        put_kstack(proc);
        kfree(proc);
        return 0;
    }
    current->state = PROC_SLEEPING;
    current->wait_state = WT_CHILD;
    local_intr_restore(intr_flag);
    schedule();
    if (current->flags & PF_EXITING) return -E_KILLED;
    goto repeat;
}


// load_icode_read is used by load_icode in LAB8
static int
load_icode_read(int fd, void *buf, size_t len, off_t offset)
{
    int ret;
    if ((ret = sysfile_seek(fd, offset, LSEEK_SET)) != 0)
    {
        return ret;
    }
    if ((ret = sysfile_read(fd, buf, len)) != len)
    {
        return (ret < 0) ? ret : -1;
    }
    return 0;
}

//lab8 function3 2414166 update load_icode

static int load_icode(int fd, int argc, char **kargv)
{
    struct mm_struct *mm = mm_create();
    if (!mm) return -E_NO_MEM;
    int ret = setup_pgdir(mm);
    if (ret) goto destroy;
    struct elfhdr eh;
    ret = load_icode_read(fd, &eh, sizeof(eh), 0);
    if (ret) goto fail;
    ret = -E_INVAL_ELF;
    if (eh.e_magic != ELF_MAGIC || eh.e_phentsize != sizeof(struct proghdr) ||
        eh.e_phoff > 0x7fffffff) goto fail;

    bool executable = 0;
    for (int i = 0; i < eh.e_phnum; i++) {
        struct proghdr ph;
        ret = load_icode_read(fd, &ph, sizeof(ph), eh.e_phoff + i * sizeof(ph));
        if (ret) goto fail;
        if (ph.p_type != ELF_PT_LOAD) continue;
        ret = -E_INVAL_ELF;
        if (ph.p_filesz > ph.p_memsz) goto fail;
        if (!ph.p_memsz) continue;
        uintptr_t start = ph.p_va;
        if (start < USERBASE || start >= USTACKTOP - USTACKSIZE ||
            ph.p_memsz > USTACKTOP - USTACKSIZE - start ||
            ph.p_offset > 0x7fffffff) goto fail;
        uintptr_t end = start + ph.p_memsz, file_end = start + ph.p_filesz;
        uint32_t flags = 0, perm = PTE_U;
        if (ph.p_flags & ELF_PF_R) { flags |= VM_READ; perm |= PTE_R; }
        if (ph.p_flags & ELF_PF_W) { flags |= VM_WRITE; perm |= PTE_R | PTE_W; }
        if (ph.p_flags & ELF_PF_X) {
            flags |= VM_EXEC;
            perm |= PTE_X;
            if (eh.e_entry >= start && eh.e_entry < end) executable = 1;
        }
        if (!flags) goto fail;
        ret = mm_map(mm, start, ph.p_memsz, flags, NULL);
        if (ret) goto fail;
        for (uintptr_t va = ROUNDDOWN(start, PGSIZE); va < end; va += PGSIZE) {
            struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
            ret = -E_NO_MEM;
            if (!page) goto fail;
            char *dst = page2kva(page);
            memset(dst, 0, PGSIZE);
            uintptr_t lo = va < start ? start : va;
            uintptr_t hi = va + PGSIZE < file_end ? va + PGSIZE : file_end;
            if (lo < hi) {
                ret = load_icode_read(fd, dst + (lo - va), hi - lo,
                                      ph.p_offset + (lo - start));
                if (ret) goto fail;
            }
        }
    }
    ret = -E_INVAL_ELF;
    if (!executable) goto fail;
    ret = mm_map(mm, USTACKTOP - USTACKSIZE, USTACKSIZE,
                 VM_READ | VM_WRITE | VM_STACK, NULL);
    if (ret) goto fail;
    // No demand paging in this kernel. Leave the bottom guard page unmapped.
    for (uintptr_t va = USTACKTOP - PGSIZE; va > USTACKTOP - USTACKSIZE; va -= PGSIZE) {
        struct Page *page = pgdir_alloc_page(mm->pgdir, va, PTE_U | PTE_R | PTE_W);
        ret = -E_NO_MEM;
        if (!page) goto fail;
        memset(page2kva(page), 0, PGSIZE);
    }
    uintptr_t sp = USTACKTOP, args[EXEC_MAX_ARG_NUM + 1];
    args[argc] = 0;
    for (int i = argc - 1; i >= 0; --i) {
        sp -= strlen(kargv[i]) + 1;
        args[i] = sp;
    }
    sp = ROUNDDOWN(sp - (argc + 2) * sizeof(uintptr_t), 16);
    if (sp < USTACKTOP - USTACKSIZE + PGSIZE) goto fail;

    mm_count_inc(mm);
    current->mm = mm;
    current->pgdir = PADDR(mm->pgdir);
    lsatp(current->pgdir);
    flush_tlb();
    asm volatile("fence.i" ::: "memory");
    uintptr_t *stack = (uintptr_t *)sp;
    stack[0] = argc;
    memcpy(stack + 1, args, (argc + 1) * sizeof(uintptr_t));
    for (int i = 0; i < argc; ++i) strcpy((char *)args[i], kargv[i]);
    struct trapframe *tf = current->tf;
    memset(tf, 0, sizeof(*tf));
    tf->gpr.sp = sp;
    tf->gpr.a0 = argc;
    tf->gpr.a1 = (uintptr_t)(stack + 1);
    tf->epc = eh.e_entry;
    tf->status = (read_csr(sstatus) | SSTATUS_SPIE) & ~(SSTATUS_SPP | SSTATUS_SIE);
    return 0;
fail:
    exit_mmap(mm);
    put_pgdir(mm);
destroy:
    mm_destroy(mm);
    return ret;
}


// this function isn't very correct in LAB8
static void
put_kargv(int argc, char **kargv)
{
    while (argc > 0)
    {
        kfree(kargv[--argc]);
    }
}

static int
copy_kargv(struct mm_struct *mm, int argc, char **kargv, const char **argv)
{
    int i, ret = -E_INVAL;
    if (!user_mem_check(mm, (uintptr_t)argv, sizeof(const char *) * argc, 0))
    {
        return ret;
    }
    for (i = 0; i < argc; i++)
    {
        char *buffer;
        if ((buffer = kmalloc(EXEC_MAX_ARG_LEN + 1)) == NULL)
        {
            goto failed_nomem;
        }
        if (!copy_string(mm, buffer, argv[i], EXEC_MAX_ARG_LEN + 1))
        {
            kfree(buffer);
            goto failed_cleanup;
        }
        kargv[i] = buffer;
    }
    return 0;

failed_nomem:
    ret = -E_NO_MEM;
failed_cleanup:
    put_kargv(i, kargv);
    return ret;
}



#define __KERNEL_EXECVE(name, path, ...) ({              \
    const char *argv[] = {path, ##__VA_ARGS__, NULL};    \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, argv);                           \
})

#define KERNEL_EXECVE(x, ...) __KERNEL_EXECVE(#x, #x, ##__VA_ARGS__)

#define KERNEL_EXECVE2(x, ...) KERNEL_EXECVE(x, ##__VA_ARGS__)

#define __KERNEL_EXECVE3(x, s, ...) KERNEL_EXECVE(x, #s, ##__VA_ARGS__)

#define KERNEL_EXECVE3(x, s, ...) __KERNEL_EXECVE3(x, s, ##__VA_ARGS__)


// FOR LAB6, set the process's priority (bigger value will get more CPU time)
void lab6_set_priority(uint32_t priority)
{
    cprintf("set priority to %d\n", priority);
    if (priority == 0)
        current->lab6_priority = 1;
    else
        current->lab6_priority = priority;
}
// do_sleep - set current process state to sleep and add timer with "time"
//          - then call scheduler. if process run again, delete timer first.
int do_sleep(unsigned int time)
{
    if (time == 0)
    {
        return 0;
    }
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
static int init_main(void *arg);
void proc_init(void)
{
    list_init(&proc_list);
    for (int i = 0; i < HASH_LIST_SIZE; i++) list_init(&hash_list[i]);
    if ((idleproc = alloc_proc()) == NULL) panic("cannot allocate idle process");
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    idleproc->filesp = files_create();
    assert(idleproc->filesp != NULL);
    files_count_inc(idleproc->filesp);
    current = idleproc;
    nr_process = 1;
    int pid = kernel_thread(init_main, NULL, 0);
    if (pid <= 0 || (initproc = find_proc(pid)) == NULL)
        panic("cannot create init process");
    set_proc_name(initproc, "init");
}

void cpu_idle(void)
{
    while (1) {
        if (current->need_resched) schedule();
    }
}



int do_execve(const char *name, int argc, const char **argv)
{
    if (argc < 1 || argc > EXEC_MAX_ARG_NUM) return -E_INVAL;
    struct mm_struct *old = current->mm;
    char *kargv[EXEC_MAX_ARG_NUM];
    char local[PROC_NAME_LEN + 1] = {0};
    lock_mm(old);
    int ret = copy_kargv(old, argc, kargv, argv);
    if (!ret && (!name || !copy_string(old, local, name, sizeof(local))))
        strncpy(local, kargv[0], PROC_NAME_LEN);
    unlock_mm(old);
    if (ret) return ret;
    files_closeall(current->filesp);
    if (old) {
        lsatp(boot_pgdir_pa);
        flush_tlb();
        current->pgdir = boot_pgdir_pa;
        current->mm = NULL;
        if (mm_count_dec(old) == 0) {
            exit_mmap(old);
            put_pgdir(old);
            mm_destroy(old);
        }
    }
    int fd = sysfile_open(kargv[0], O_RDONLY);
    ret = fd;
    if (fd >= 0) {
        ret = load_icode(fd, argc, kargv);
        sysfile_close(fd);
    }
    put_kargv(argc, kargv);
    if (ret) return do_exit(ret);
    set_proc_name(current, local);
    return 0;
}

static int kernel_execve(const char *name, const char **argv)
{
    struct trapframe tf;
    current->tf = &tf;
    int argc = 0;
    while (argv[argc]) argc++;
    int ret = do_execve(name, argc, argv);
    if (!ret) forkrets(&tf);
    return ret;
}

static int user_main(void *arg)
{
#ifdef LAB9_MMAP_TEST
    KERNEL_EXECVE(testmmap);
#else
    KERNEL_EXECVE(sh);
#endif
    panic("cannot start sh");
}

static int init_main(void *arg)
{
    char disk[] = "disk0:";
    assert(vfs_set_bootfs(disk) == 0);
    int pid = kernel_thread(user_main, NULL, 0);
    assert(pid > 0);
    while (do_wait(0, NULL) == 0) schedule();
    fs_cleanup();
    while (1) schedule();
}

#include <defs.h>
#include <stdio.h>
#include <list.h>
#include <proc.h>
#include <sem.h>
#include <probe.h>
#ifdef LAB7_CHALLENGE

#define PROBE_MAX_CHAIN 16

static int probe_deadlock_count;
static int probe_reentry_count;
static int probe_overlap_count;
static int probe_check_count;

static int
probe_real_holder(semaphore_t *sem)
{
    return sem == NULL ? 0 : sem->holder_pid;
}

static semaphore_t *
probe_real_wait(int pid)
{
    struct proc_struct *proc = find_proc(pid);
    return (proc == NULL) ? NULL : (semaphore_t *)proc->wait_sem;
}

/*
 * Follow the wait-for chain:
 *   start_pid waits on sem -> sem is held by pid H -> H waits on another sem ...
 * If the chain returns to start_pid, a deadlock cycle exists.
 */
int
sync_probe_detect_cycle(int start_pid, semaphore_t *sem,
                        sync_probe_holder_fn holder_of,
                        sync_probe_wait_fn wait_of,
                        int max_pid)
{
    semaphore_t *visited[PROBE_MAX_CHAIN];
    int depth = 0;

    if (sem == NULL || holder_of == NULL || wait_of == NULL) {
        return 0;
    }
    while (depth < PROBE_MAX_CHAIN) {
        int holder = holder_of(sem);
        if (holder <= 0 || holder >= max_pid) {
            return 0;
        }
        if (holder == start_pid) {
            return 1;
        }
        for (int i = 0; i < depth; i++) {
            if (visited[i] == sem) {
                return 0;
            }
        }
        visited[depth++] = sem;
        sem = wait_of(holder);
        if (sem == NULL) {
            return 0;
        }
    }
    return 0;
}

int
sync_probe_observe_acquire(semaphore_t *sem, int pid, int verbose)
{
    int kind = 0;

    if (sem == NULL || !sem->mutex_like || pid == 0) {
        return 0;
    }
    probe_check_count++;
    if (sem->holder_pid == pid) {
        probe_reentry_count++;
        kind = 1;
        if (verbose) {
            cprintf("[lab7 probe] reentrant lock: pid=%d sem=%p\n", pid, sem);
        }
    }
    else if (sem->holder_pid != 0) {
        probe_overlap_count++;
        kind = 2;
        if (verbose) {
            cprintf("[lab7 probe] critical-section overlap: sem=%p holder=%d new=%d\n",
                    sem, sem->holder_pid, pid);
        }
    }
    return kind;
}

void
sync_probe_on_acquire(semaphore_t *sem)
{
    int pid = (current == NULL) ? 0 : current->pid;

    if (sem == NULL || !sem->mutex_like) {
        return;
    }
    sync_probe_observe_acquire(sem, pid, 1);
    sem->holder_pid = pid;
}

void
sync_probe_on_wait(semaphore_t *sem)
{
    int pid = (current == NULL) ? 0 : current->pid;

    if (sem == NULL || pid <= 0) {
        return;
    }
    if (sync_probe_detect_cycle(pid, sem, probe_real_holder,
                                probe_real_wait, MAX_PID)) {
        probe_deadlock_count++;
        cprintf("[lab7 probe] deadlock cycle detected: pid=%d waits sem=%p\n",
                pid, sem);
        cprintf("[lab7 probe] system enters sync-monitor state "
                "(diagnostic snapshot, no panic)\n");
        list_entry_t *head = &proc_list, *le = head;
        int shown = 0;
        while ((le = list_next(le)) != head && shown < 8) {
            struct proc_struct *p = le2proc(le, list_link);
            if (p->wait_sem != NULL) {
                cprintf("[lab7 probe]   pid=%d state=%d waits sem=%p\n",
                        p->pid, p->state, p->wait_sem);
                shown++;
            }
        }
    }
}

void
sync_probe_dump(void)
{
    cprintf("[lab7 probe] checks=%d deadlock=%d reentry=%d overlap=%d\n",
            probe_check_count, probe_deadlock_count,
            probe_reentry_count, probe_overlap_count);
}

static int
probe_test_holder(semaphore_t *sem)
{
    return sem->holder_pid;
}

static semaphore_t *probe_test_waits[4];
static semaphore_t *
probe_test_wait(int pid)
{
    return (pid < 0 || pid >= 4) ? NULL : probe_test_waits[pid];
}

int
sync_probe_self_test(void)
{
    semaphore_t s0, s1, s2, s3, s4;
    int ok = 1;

    sem_init(&s0, 1);
    sem_init(&s1, 1);
    sem_init(&s2, 1);
    sem_init(&s3, 1);
    sem_init(&s4, 1);

    /* pid 0 waits s0 (held by 1); pid 1 waits s1 (held by 2);
     * pid 2 waits s2 (held by 0) -> three-node cycle. */
    s0.holder_pid = 1;
    s1.holder_pid = 2;
    s2.holder_pid = 0;
    probe_test_waits[0] = NULL;
    probe_test_waits[1] = &s1;
    probe_test_waits[2] = &s2;
    probe_test_waits[3] = NULL;
    if (!sync_probe_detect_cycle(0, &s0, probe_test_holder,
                                 probe_test_wait, 4)) {
        ok = 0;
    }

    /* No cycle when the chain ends at a thread that is not waiting. */
    s0.holder_pid = 1;
    probe_test_waits[0] = NULL;
    probe_test_waits[1] = NULL;
    if (sync_probe_detect_cycle(0, &s0, probe_test_holder,
                                probe_test_wait, 4)) {
        ok = 0;
    }

    /* Reentrant acquisition: same pid already owns the binary semaphore. */
    s3.holder_pid = 3;
    if (sync_probe_observe_acquire(&s3, 3, 1) != 1) {
        ok = 0;
    }
    /* Two-owner overlap: another pid observes a non-zero holder. */
    s4.holder_pid = 3;
    if (sync_probe_observe_acquire(&s4, 4, 1) != 2) {
        ok = 0;
    }

    if (ok) {
        cprintf("[Challenge 1] Deadlock/Reentrancy Probe: PASS\n");
    }
    else {
        cprintf("[Challenge 1] Deadlock/Reentrancy Probe: FAIL\n");
    }
    return ok;
}
#endif /* LAB7_CHALLENGE */

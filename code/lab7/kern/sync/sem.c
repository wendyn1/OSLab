#include <defs.h>
#include <wait.h>
#include <atomic.h>
#include <kmalloc.h>
#include <sem.h>
#include <proc.h>
#include <sync.h>
#include <assert.h>
#ifdef LAB7_CHALLENGE
#include <probe.h>
#endif

void
sem_init(semaphore_t *sem, int value) {
    sem->value = value;
    wait_queue_init(&(sem->wait_queue));
    sem->holder_pid = 0;
    sem->mutex_like = (value == 1);
}

static __noinline void __up(semaphore_t *sem, uint32_t wait_state) {
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        wait_t *wait;
        if ((wait = wait_queue_first(&(sem->wait_queue))) == NULL) {
            sem->value ++;
#ifdef LAB7_CHALLENGE
            sem->holder_pid = 0;
#endif
        }
        else {
            assert(wait->proc->wait_state == wait_state);
#ifdef LAB7_CHALLENGE
            sem->holder_pid = 0; // ownership is handed to the woken waiter
#endif
            wakeup_wait(&(sem->wait_queue), wait, wait_state, 1);
        }
    }
    local_intr_restore(intr_flag);
}

static __noinline uint32_t __down(semaphore_t *sem, uint32_t wait_state) {
    bool intr_flag;
    local_intr_save(intr_flag);
    if (sem->value > 0) {
        sem->value --;
        local_intr_restore(intr_flag);
#ifdef LAB7_CHALLENGE
        sync_probe_on_acquire(sem);
#endif
        return 0;
    }
    wait_t __wait, *wait = &__wait;
#ifdef LAB7_CHALLENGE
    if (current != NULL) {
        current->wait_sem = sem;
        sync_probe_on_wait(sem);
    }
#endif
    wait_current_set(&(sem->wait_queue), wait, wait_state);
    local_intr_restore(intr_flag);

    schedule();

    local_intr_save(intr_flag);
    wait_current_del(&(sem->wait_queue), wait);
    local_intr_restore(intr_flag);
#ifdef LAB7_CHALLENGE
    if (current != NULL) {
        current->wait_sem = NULL;
    }
    sync_probe_on_acquire(sem);
#endif

    if (wait->wakeup_flags != wait_state) {
        return wait->wakeup_flags;
    }
    return 0;
}

void
up(semaphore_t *sem) {
    __up(sem, WT_KSEM);
}

void
down(semaphore_t *sem) {
    uint32_t flags = __down(sem, WT_KSEM);
    assert(flags == 0);
}

bool
try_down(semaphore_t *sem) {
    bool intr_flag, ret = 0;
    local_intr_save(intr_flag);
    if (sem->value > 0) {
        sem->value --, ret = 1;
    }
    local_intr_restore(intr_flag);
#ifdef LAB7_CHALLENGE
    if (ret) {
        sync_probe_on_acquire(sem);
    }
#endif
    return ret;
}


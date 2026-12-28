#include <defs.h>
#include <stdio.h>
#include <proc.h>
#include <sched.h>
#include <kmalloc.h>
#include <sync.h>
#include <assert.h>
#include <rcu.h>
#ifdef LAB7_CHALLENGE

static rcu_head_t *rcu_pending;

void
rcu_read_lock(void)
{
    if (current != NULL) {
        current->rcu_read_depth++;
    }
}

void
rcu_read_unlock(void)
{
    if (current != NULL && current->rcu_read_depth > 0) {
        current->rcu_read_depth--;
    }
}

int
rcu_readers_active(void)
{
    if (current == NULL) {
        return 0;
    }
    list_entry_t *head = &proc_list, *le = head;
    while ((le = list_next(le)) != head) {
        struct proc_struct *p = le2proc(le, list_link);
        if (p->rcu_read_depth > 0) {
            return 1;
        }
    }
    return 0;
}

void
rcu_process_callbacks(void)
{
    rcu_head_t *list;
    bool intr_flag;

    if (rcu_readers_active()) {
        return;
    }
    local_intr_save(intr_flag);
    list = rcu_pending;
    rcu_pending = NULL;
    local_intr_restore(intr_flag);

    while (list != NULL) {
        rcu_head_t *next = list->next;
        list->func(list->arg);
        list = next;
    }
}

void
call_rcu(rcu_head_t *head, rcu_callback_t func, void *arg)
{
    bool intr_flag;

    if (head == NULL || func == NULL) {
        return;
    }
    head->func = func;
    head->arg = arg;
    local_intr_save(intr_flag);
    head->next = rcu_pending;
    rcu_pending = head;
    local_intr_restore(intr_flag);

    rcu_process_callbacks();
}

void
synchronize_rcu(void)
{
    if (current != NULL && current->rcu_read_depth > 0) {
        panic("synchronize_rcu called from an RCU read-side section");
    }
    while (rcu_readers_active()) {
        schedule();
    }
    rcu_process_callbacks();
}

/* ---------------- Challenge 2 self-test ---------------- */

struct rcu_test_obj {
    int value;
    rcu_head_t head;
};

static struct rcu_test_obj *rcu_test_ptr;
static volatile int rcu_seen_old;
static volatile int rcu_seen_new;
static volatile int rcu_old_freed;
static volatile int rcu_readers_left;

static int
rcu_test_reader(void *arg)
{
    (void)arg;
    for (int i = 0; i < 3; i++) {
        rcu_read_lock();
        struct rcu_test_obj *p = rcu_dereference(rcu_test_ptr);
        if (p != NULL) {
            if (p->value == 1) {
                rcu_seen_old++;
            }
            else if (p->value == 2) {
                rcu_seen_new++;
            }
        }
        do_sleep(3);
        rcu_read_unlock();
        do_sleep(1);
    }
    rcu_readers_left++;
    return 0;
}

static void
rcu_test_free(void *arg)
{
    struct rcu_test_obj *p = (struct rcu_test_obj *)arg;
    rcu_old_freed = 1;
    kfree(p);
}

int
rcu_self_test(void)
{
    struct rcu_test_obj *old, *newobj;
    int p1, p2, ok = 1;

    rcu_seen_old = 0;
    rcu_seen_new = 0;
    rcu_old_freed = 0;
    rcu_readers_left = 0;

    old = (struct rcu_test_obj *)kmalloc(sizeof(*old));
    newobj = (struct rcu_test_obj *)kmalloc(sizeof(*newobj));
    if (old == NULL || newobj == NULL) {
        if (old != NULL) kfree(old);
        if (newobj != NULL) kfree(newobj);
        cprintf("[Challenge 2] Simplified RCU: FAIL (kmalloc)\n");
        return 0;
    }
    old->value = 1;
    newobj->value = 2;
    rcu_test_ptr = old;

    p1 = kernel_thread(rcu_test_reader, NULL, 0);
    p2 = kernel_thread(rcu_test_reader, NULL, 0);
    if (p1 <= 0 || p2 <= 0) {
        cprintf("[Challenge 2] Simplified RCU: FAIL (thread)\n");
        return 0;
    }

    do_sleep(2); // let both readers enter the read-side section
    rcu_assign_pointer(rcu_test_ptr, newobj);
    synchronize_rcu();

    /* No reader can still hold the old pointer here. */
    call_rcu(&old->head, rcu_test_free, old);
    do_wait(p1, NULL);
    do_wait(p2, NULL);
    kfree(newobj);
    rcu_test_ptr = NULL;

    if (rcu_seen_old == 0 || rcu_seen_new == 0 ||
        !rcu_old_freed || rcu_readers_left != 2) {
        ok = 0;
    }
    if (ok) {
        cprintf("[Challenge 2] Simplified RCU: PASS\n");
    }
    else {
        cprintf("[Challenge 2] Simplified RCU: FAIL "
                "(old=%d new=%d freed=%d readers=%d)\n",
                rcu_seen_old, rcu_seen_new, rcu_old_freed, rcu_readers_left);
    }
    return ok;
}
#endif /* LAB7_CHALLENGE */

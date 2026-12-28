#ifndef __KERN_SYNC_RCU_H__
#define __KERN_SYNC_RCU_H__

#include <defs.h>

typedef void (*rcu_callback_t)(void *arg);

typedef struct rcu_head {
    struct rcu_head *next;
    rcu_callback_t func;
    void *arg;
} rcu_head_t;

void rcu_read_lock(void);
void rcu_read_unlock(void);
int rcu_readers_active(void);
void synchronize_rcu(void);
void call_rcu(rcu_head_t *head, rcu_callback_t func, void *arg);
void rcu_process_callbacks(void);
int rcu_self_test(void);

/* Single-hart simplified RCU publish/subscribe helpers. */
#define rcu_assign_pointer(p, v) do { \
    asm volatile("" ::: "memory");    \
    (p) = (v);                        \
    asm volatile("" ::: "memory");    \
} while (0)

#define rcu_dereference(p) ({         \
    __typeof__(p) __rcu_p = (p);      \
    asm volatile("" ::: "memory");    \
    __rcu_p;                          \
})

#endif /* !__KERN_SYNC_RCU_H__ */

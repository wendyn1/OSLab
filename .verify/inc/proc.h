#ifndef PROC_H
#define PROC_H
#include <defs.h>
#include <stddef.h>
#include <skew_heap.h>
struct run_queue;
struct proc_struct {
    int pid;
    struct run_queue *rq;
    int time_slice;
    int need_resched;
    skew_heap_entry_t lab6_run_pool;
    uint32_t lab6_stride;
    uint32_t lab6_priority;
};
#define le2proc(le, member) ((struct proc_struct *)((char *)(le) - offsetof(struct proc_struct, member)))
#endif

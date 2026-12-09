#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "E:/OS/OSLab/code/lab6/kern/schedule/default_sched_stride.c"

static struct proc_struct procs[5];
static struct run_queue rq;

int main(void)
{
    int i, n;
    unsigned long long counts[5] = {0, 0, 0, 0, 0};

    memset(&rq, 0, sizeof(rq));
    stride_sched_class.init(&rq);
    if (rq.proc_num != 0 || rq.lab6_run_pool != NULL || rq.max_time_slice != MAX_TIME_SLICE) {
        printf("init boundary FAIL\n");
        return 1;
    }
    if (stride_sched_class.pick_next(&rq) != NULL) {
        printf("empty pick FAIL\n");
        return 2;
    }

    for (i = 0; i < 5; i++) {
        memset(&procs[i], 0, sizeof(procs[i]));
        procs[i].pid = i + 1;
        procs[i].lab6_priority = (unsigned int)(i + 1);
        stride_sched_class.enqueue(&rq, &procs[i]);
    }
    if (rq.proc_num != 5) {
        printf("enqueue FAIL\n");
        return 3;
    }

    for (n = 0; n < 100000; n++) {
        struct proc_struct *p = stride_sched_class.pick_next(&rq);
        if (p == NULL) {
            printf("pick NULL FAIL\n");
            return 4;
        }
        counts[p->pid - 1]++;
        stride_sched_class.dequeue(&rq, p);
        stride_sched_class.enqueue(&rq, p);
    }

    printf("priority  counts   share/priority\n");
    for (i = 0; i < 5; i++) {
        double per_priority = (double)counts[i] * 100.0 / (double)counts[0] / (double)(i + 1);
        printf("   %d     %7llu      %.2f%%\n", i + 1, counts[i], per_priority);
        if (counts[i] < counts[0] * (unsigned long long)(i + 1) * 97 / 100 ||
            counts[i] > counts[0] * (unsigned long long)(i + 1) * 103 / 100) {
            printf("ratio FAIL at priority %d\n", i + 1);
            return 5;
        }
    }

    /* 32-bit wrap-around: 0 is theoretically larger than 0xFFFFFFFF after wrap. */
    procs[0].lab6_stride = 0x00000005u;
    procs[1].lab6_stride = 0xFFFFFFF0u;
    if (proc_stride_comp_f(&procs[0].lab6_run_pool, &procs[1].lab6_run_pool) <= 0) {
        printf("wrap compare FAIL\n");
        return 6;
    }
    puts("wrap-around comparison PASS");

    /* priority 0 must not divide by zero; tick must request reschedule. */
    procs[2].lab6_priority = 0;
    procs[2].time_slice = 1;
    procs[2].need_resched = 0;
    stride_sched_class.proc_tick(&rq, &procs[2]);
    if (procs[2].time_slice != 0 || procs[2].need_resched != 1 || stride_pass(&procs[2]) == 0) {
        printf("zero priority/tick FAIL\n");
        return 7;
    }
    puts("stride logic PASS");
    return 0;
}

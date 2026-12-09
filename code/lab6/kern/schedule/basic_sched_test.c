#include <defs.h>
#include <proc.h>
#include <sched.h>
#include <default_sched.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

#ifdef LAB6_B_TEST
// Deterministic single-CPU workload replay using the real scheduling classes.
// One simulated tick is one CPU service unit; context-switch cost is zero.
// This is policy-level validation, not measured application wall-clock latency.
static struct proc_struct jobs[6];

static void replay(struct sched_class *policy, const char *name,
                   const int *arrival, const int *service, int n)
{
    struct run_queue q;
    memset(&q, 0, sizeof(q));
    q.max_time_slice = 2;
    policy->init(&q);
    memset(jobs, 0, sizeof(jobs));
    int remaining[6], first[6], finish[6];
    for (int i = 0; i < n; i++) {
        jobs[i].pid = i + 1;
        jobs[i].lab6_burst_estimate = service[i];
        list_init(&jobs[i].run_link);
        remaining[i] = service[i]; first[i] = finish[i] = -1;
    }
    int done = 0, time = 0, dispatches = 0;
    struct proc_struct *running = NULL;
    while (done < n && time < 10000) {
        for (int i = 0; i < n; i++) {
            if (arrival[i] == time) policy->enqueue(&q, &jobs[i]);
        }
        if (running == NULL) {
            running = policy->pick_next(&q);
            if (running != NULL) {
                policy->dequeue(&q, running);
                int j = running->pid - 1;
                if (first[j] < 0) first[j] = time;
                running->need_resched = 0;
                dispatches++;
            }
        }
        if (running == NULL) { time++; continue; }
        int j = running->pid - 1;
        remaining[j]--;
        policy->proc_tick(&q, running);
        time++;
        if (remaining[j] == 0) {
            finish[j] = time;
            done++;
            running = NULL;
        } else if (running->need_resched) {
            policy->enqueue(&q, running);
            running = NULL;
        }
    }
    assert(done == n && q.proc_num == 0 && policy->pick_next(&q) == NULL);
    int wait = 0, response = 0, turnaround = 0;
    cprintf("[B workload] %s policy=%s\n", name, policy->name);
    for (int i = 0; i < n; i++) {
        int turn = finish[i] - arrival[i];
        assert(first[i] >= arrival[i] && turn >= service[i]);
        wait += turn - service[i]; response += first[i] - arrival[i]; turnaround += turn;
        cprintf(" job=%d arrival=%d service=%d first=%d finish=%d wait=%d response=%d turnaround=%d\n",
                i+1, arrival[i], service[i], first[i], finish[i], turn-service[i], first[i]-arrival[i], turn);
    }
    cprintf("[B metrics] %s %s n=%d wait_sum=%d response_sum=%d turnaround_sum=%d dispatches=%d\n",
            name, policy->name, n, wait, response, turnaround, dispatches);
}

void lab6_b_selftest(void)
{
    struct run_queue q;
    memset(&q, 0, sizeof(q));
    default_sched_class.init(&q);
    assert(q.max_time_slice == MAX_TIME_SLICE && q.proc_num == 0);
    assert(default_sched_class.pick_next(&q) == NULL);
    memset(jobs, 0, sizeof(jobs));
    list_init(&jobs[0].run_link);
    list_init(&jobs[1].run_link);
    default_sched_class.enqueue(&q, &jobs[0]);
    default_sched_class.enqueue(&q, &jobs[1]);
    assert(default_sched_class.pick_next(&q) == &jobs[0]);
    default_sched_class.dequeue(&q, &jobs[0]);
    jobs[0].time_slice = 1;
    default_sched_class.proc_tick(&q, &jobs[0]);
    assert(jobs[0].need_resched && jobs[0].time_slice == 0);
    default_sched_class.enqueue(&q, &jobs[0]);
    assert(default_sched_class.pick_next(&q) == &jobs[1]);
    default_sched_class.dequeue(&q, &jobs[1]);
    default_sched_class.dequeue(&q, &jobs[0]);
    assert(q.proc_num == 0 && list_empty(&jobs[0].run_link));
    cprintf("[B RR invariants] PASS\n");
    // Residual quantum is retained; invalid quantum is reset.
    jobs[0].time_slice = 2;
    default_sched_class.enqueue(&q, &jobs[0]);
    assert(jobs[0].time_slice == 2);
    default_sched_class.dequeue(&q, &jobs[0]);
    jobs[0].time_slice = MAX_TIME_SLICE + 1;
    default_sched_class.enqueue(&q, &jobs[0]);
    assert(jobs[0].time_slice == MAX_TIME_SLICE);
    default_sched_class.dequeue(&q, &jobs[0]);
    // Non-preemptive policies must not request a switch on a timer tick.
    jobs[0].need_resched = 0;
    fifo_sched_class.proc_tick(&q, &jobs[0]);
    sjf_sched_class.proc_tick(&q, &jobs[0]);
    assert(jobs[0].need_resched == 0);
    // Growing quantum is finite even for a CPU-bound job.
    for (int i = 0; i < 12; i++) {
        jobs[0].time_slice = 0;
        growing_sched_class.enqueue(&q, &jobs[0]);
        assert(jobs[0].time_slice > 0 && jobs[0].lab6_quantum <= 8 * MAX_TIME_SLICE);
        growing_sched_class.dequeue(&q, &jobs[0]);
    }
    assert(jobs[0].lab6_quantum == 8 * MAX_TIME_SLICE);
    cprintf("[B policy boundaries] PASS\n");
    struct sched_class *policies[] = {&default_sched_class, &fifo_sched_class, &sjf_sched_class, &growing_sched_class};
    const int a0[] = {0,0,0}, b0[] = {8,4,2};
    const int a1[] = {0,1,3,6}, b1[] = {12,2,4,1};
    const int a2[] = {0,0,0}, b2[] = {20,20,20};
    for (int i = 0; i < 4; i++) {
        replay(policies[i], "mixed", a0, b0, 3);
        replay(policies[i], "arrivals", a1, b1, 4);
        replay(policies[i], "cpu-heavy", a2, b2, 3);
    }
    cprintf("[B Challenge1] PASS\n");
}
#endif

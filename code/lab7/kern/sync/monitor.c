#include <stdio.h>
#include <monitor.h>
#include <kmalloc.h>
#include <assert.h>


// Initialize monitor.
void     
monitor_init (monitor_t * mtp, size_t num_cv) {
    int i;
    assert(num_cv>0);
    mtp->next_count = 0;
    mtp->cv = NULL;
    sem_init(&(mtp->mutex), 1); //unlocked
    sem_init(&(mtp->next), 0);
    mtp->cv =(condvar_t *) kmalloc(sizeof(condvar_t)*num_cv);
    assert(mtp->cv!=NULL);
    for(i=0; i<num_cv; i++){
        mtp->cv[i].count=0;
        sem_init(&(mtp->cv[i].sem),0);
        mtp->cv[i].owner=mtp;
    }
}

// Free monitor.
void
monitor_free (monitor_t * mtp, size_t num_cv) {
    kfree(mtp->cv);
}

//lab7 function1 2411061
/* Hoare 管程语义：条件变量本身不带互斥，等待/通知都必须维护管程的
 * mutex 与 next 信号量，保证任一时刻只有一个线程在管程内执行。
 * cond_wait：记录等待者，让出管程（优先唤醒因 signal 而阻塞的信号者），
 *             在 cv->sem 上睡眠；被唤醒后重新持有管程并减少等待计数。
 * cond_signal：若有等待者，则把管程交给其中一个等待者，自己转入 next
 *             队列睡眠；等待者离开管程时会 up(next) 把自己唤醒。 */
void
cond_wait(condvar_t *cv)
{
    cv->count++;
    if (cv->owner->next_count > 0) {
        up(&(cv->owner->next));
    } else {
        up(&(cv->owner->mutex));
    }
    down(&(cv->sem));
    cv->count--;
}

void
cond_signal(condvar_t *cv)
{
    if (cv->count > 0) {
        cv->owner->next_count++;
        up(&(cv->sem));
        down(&(cv->owner->next));
        cv->owner->next_count--;
    }
}

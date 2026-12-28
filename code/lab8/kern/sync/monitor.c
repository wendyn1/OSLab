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

//lab7:填写你在lab7中实现的代码


void cond_signal(condvar_t *cv) {
    monitor_t *m = cv->owner;
    if (cv->count > 0) {
        m->next_count++;
        up(&cv->sem);
        down(&m->next);
        m->next_count--;
    }
}

void cond_wait(condvar_t *cv) {
    monitor_t *m = cv->owner;
    cv->count++;
    up(m->next_count ? &m->next : &m->mutex);
    down(&cv->sem);
    cv->count--;
}

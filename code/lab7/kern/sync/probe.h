#include <defs.h>
#include <sem.h>

typedef int (*sync_probe_holder_fn)(semaphore_t *sem);
typedef semaphore_t *(*sync_probe_wait_fn)(int pid);

int sync_probe_detect_cycle(int start_pid, semaphore_t *sem,
                            sync_probe_holder_fn holder_of,
                            sync_probe_wait_fn wait_of,
                            int max_pid);
int sync_probe_observe_acquire(semaphore_t *sem, int pid, int verbose);
void sync_probe_on_acquire(semaphore_t *sem);
void sync_probe_on_wait(semaphore_t *sem);
void sync_probe_dump(void);
int sync_probe_self_test(void);

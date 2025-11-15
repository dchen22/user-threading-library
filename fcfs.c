/*
 * fcfs.c
 *
 * Implementation of a first-come first-served scheduler.
 * Becomes round-robin once preemption is enabled.
 */

#include "ut369.h"
#include "queue.h"
#include "thread.h"
#include "schedule.h"
#include <stdlib.h>
#include <assert.h>

struct _fifo_queue * queue;

int 
fcfs_init(void)
{
    queue = queue_create(THREAD_MAX_THREADS);
    if (queue != NULL) {
        return 0;
    }
    else {
        return THREAD_NOMEMORY;
    }
}

int
fcfs_enqueue(struct thread * thread)
{
    return queue_push(queue, thread);
}

struct thread *
fcfs_dequeue(void)
{
    return queue_pop(queue);
}

struct thread *
fcfs_remove(Tid tid)
{
    return queue_remove(queue, tid);
}

void
fcfs_destroy(void)
{
    queue_destroy(queue);
}
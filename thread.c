/*
 * thread.c
 *
 * Implementation of the threading library.
 */

#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <ucontext.h>
#include "ut369.h"
#include "queue.h"
#include "thread.h"
#include "schedule.h"
#include "interrupt.h"
#include <unistd.h>


/* TODO: put your global variables here */
int thread_counter = 0;
int most_recent_tid = -1;
struct thread * thread_storage[THREAD_MAX_THREADS];
// extern ucontext_t main_context;

struct thread * current_thread = NULL;

// function declarations
int use_thread_id(struct thread *thread_ptr, int id);
int generate_thread_id(struct thread *thread_ptr);
void free_thread(struct thread * t);
int free_thread_id(struct thread *thread_ptr);
void increase_thread_count();
void decrease_thread_count();

/**************************************************************************
 * Cooperative threads: Refer to ut369.h and this file for the detailed 
 *                      descriptions of the functions you need to implement. 
 **************************************************************************/

/* Initialize the thread subsystem */
void
thread_init(void)
{
	// initialize thread storage
    for (int i = 0; i < THREAD_MAX_THREADS; i++) {
        thread_storage[i] = NULL;
    }

    // create thread0
    struct thread *thread0 = malloc(sizeof(struct thread));
    if (thread0 == NULL) {
        // printf("Error creating first thread\n");
        exit(1);
    }

    // initialize thread0
    use_thread_id(thread0, 0);  
    getcontext(&(thread0->context));  
	// printf("thread0 get context return\n");
    thread0->stack = NULL;  // thread0 doesn't need its own stack
	thread0->state = STATE_RUNNING;
	thread0->live_stack = true;
	// scheduler->enqueue(thread0);
	increase_thread_count();
	
    // current thread is thread 0
    current_thread = thread0;  
}

/* Returns the tid of the current running thread. */
Tid
thread_id(void)
{
	if (current_thread == NULL) {
		return THREAD_INVALID;
	}
	return current_thread->id;
}

/* Return the thread structure of the thread with identifier tid, or NULL if 
 * does not exist. Used by thread_yield and thread_wait's placeholder 
 * implementation.
 */
static struct thread * 
thread_get(Tid tid)
{
	return thread_storage[tid];
}

/* Return whether the thread with identifier tid is runnable.
 * Used by thread_yield and thread_wait's placeholder implementation
 */
static bool
thread_runnable(Tid tid)
{
	if (tid < 0 || tid >= THREAD_MAX_THREADS || thread_storage[tid] == NULL) {
		return false;
	}
	return ((thread_storage[tid])->state == STATE_RUNNABLE || thread_storage[tid]->state == STATE_RUNNING);
}

/* Context switch to the next thread. Used by thread_yield. */
static void thread_switch(struct thread *next) {
    struct thread *current = current_thread;

    assert(current != NULL);

    // // Do nothing if switching to the same thread
    // if (current == next) {
	// 	printf("switching to same thread\n");
    //     return;
    // }
	volatile int setcontext_called = 0;
	getcontext(&(current->context));
    if (setcontext_called == 0) {
        // ✅ Mark current thread as RUNNABLE and enqueue it if still active
        if (current->state == STATE_RUNNING) {
            current->state = STATE_RUNNABLE;

        }

        // remove next thread
        scheduler->remove(next->id);  

        // switch to next thread
        current_thread = next;
        if (thread_runnable(next->id)) next->state = STATE_RUNNING;

        // printf("Switching to thread %d\n", next->id);
		// sleep(1);
		setcontext_called = 1;
        setcontext(&(next->context));  

    }

}


/* Voluntarily pauses the execution of current thread and invokes scheduler
 * to switch to another thread.
 */
Tid thread_yield(Tid want_tid)
{
    struct thread *yielding_thread = thread_get(thread_id());
    struct thread *next_thread;

    if (want_tid == THREAD_ANY) {
        next_thread = scheduler->dequeue();
        if (next_thread == NULL) {
            return THREAD_NONE;
        }
    } else {
        if (want_tid == yielding_thread->id) {
            return yielding_thread->id; // Already running, no need to yield
        }

        next_thread = scheduler->remove(want_tid);

		// TODO: maybe we don't have to do this
        if (next_thread == NULL) {
            return THREAD_INVALID;
        }
    }

	// printf("%d yielding to %d\n", yielding_thread->id, next_thread->id);

    // Save the current context
	getcontext(&(yielding_thread->context));

	yielding_thread->state = STATE_RUNNABLE;
	scheduler->enqueue(yielding_thread); // Add to ready queue

	// make sure it is runnable
	if (thread_runnable(next_thread->id)) {
		next_thread->state = STATE_RUNNING;
	}
	
	int id_of_next_thread = next_thread->id; // in case we free next_thread during the switch
	thread_switch(next_thread);

	// printf("back to %d\n", yielding_thread->id);
	assert(next_thread != NULL);
    return id_of_next_thread;
}


/* Fully clean up a thread structure and make its tid available for reuse.
 * Used by thread_wait's placeholder implementation
 */
static void
thread_destroy(struct thread * dead)
{
	assert(dead != NULL);

	// TODO: is this correct?
	scheduler->remove(dead->id);

	free_thread(dead);
	free_thread_id(dead);

	(void)dead;
}

/* New thread starts by calling thread_stub. The arguments to thread_stub are
 * the thread_main() function, and one argument to the thread_main() function. 
 */
static void
thread_stub(int (*thread_main)(void *), void *arg)
{
	int ret = thread_main(arg); // call thread_main() function with arg
	thread_exit(ret);
}

Tid
thread_create(int (*fn)(void *), void *parg)
{
	// create new thread pointer
	struct thread * thread_ptr = malloc(sizeof(struct thread));
	if (thread_ptr == NULL) {
		return THREAD_NOMEMORY;
	}
	
	// check for too many threads
	if (generate_thread_id(thread_ptr) == THREAD_NOMORE) {
		// printf("too many threads (%d)\n", thread_counter);
		free_thread_id(thread_ptr);
		free(thread_ptr);
		return THREAD_NOMORE;
	}

	// now allocate stack
	// need up to extra 16 bytes to align stack	
	void * stack = malloc(THREAD_MIN_STACK + 16);		// DO NOT FORGET TO FREE

	// no space for stack
	if (stack == NULL) {
		free_thread_id(thread_ptr);
		free(thread_ptr);
		return THREAD_NOMEMORY;
	}

	thread_ptr->stack = stack;
	// set to runnable
	thread_ptr->state = STATE_RUNNABLE;
	
	// TODO: align stack pointer to 16 bytes
	uintptr_t stack_bottom = (uintptr_t)(stack) + THREAD_MIN_STACK;  
	uintptr_t aligned_stack = (stack_bottom & ~0xF) + 8;  // ignore last byte
	thread_ptr->live_stack = true;

	// save context to resume execution
	getcontext(&(thread_ptr->context));
	
	// TODO: modify context
	// (thread_ptr->context).uc_stack.ss_sp = aligned_stack;
	// (thread_ptr->context).uc_stack.ss_size = THREAD_MIN_STACK;
    thread_ptr->context.uc_mcontext.gregs[REG_RSP] = aligned_stack;
    thread_ptr->context.uc_mcontext.gregs[REG_RIP] = (uintptr_t)thread_stub; 
    thread_ptr->context.uc_mcontext.gregs[REG_RDI] = (uintptr_t)fn;        
    thread_ptr->context.uc_mcontext.gregs[REG_RSI] = (uintptr_t)parg;

	// TODO: add thread to thread scheduler
	if (scheduler->enqueue(thread_ptr) != 0) {
		// printf("could not add thread to scheduler\n");
		free(thread_ptr->stack);
		thread_ptr->live_stack = false;
		free_thread_id(thread_ptr);
		free(thread_ptr);
		return THREAD_NOMORE;
	}

	return thread_ptr->id;
}

Tid
thread_kill(Tid tid)
{
	if (tid == thread_id() || tid < 0 || tid > THREAD_MAX_THREADS-1) {
		return THREAD_INVALID;
	}
	struct thread * target_thread = thread_get(tid);
	if (target_thread == NULL) {
		return THREAD_INVALID;
	}

	// // TODO: is this correct? (NO, DO NOT REMOVE KILLED THREADS FROM SCHEDULDER... 
	// // remember, killed threads should run thread_exit() the NEXT TIME THEY ARE RUN... so they have to remain in scheduler)
	// scheduler->remove(tid);

	// if it has already exited, succeed with no effect
	if (target_thread->state == STATE_EXITED) {
		return tid;
	}

	target_thread->state = STATE_DEAD;	// killed state
    target_thread->context.uc_mcontext.gregs[REG_RIP] = (uintptr_t)thread_exit;	// next time the killed thread runs, it should exit 
    target_thread->context.uc_mcontext.gregs[REG_RDI] = THREAD_KILLED;	// exit with exit code THREAD_KILLED

	return tid;
}

void
thread_exit(int exit_code)
{
	// we must free current thread
	struct thread * current = thread_get(thread_id());

	if (current == NULL) {
		// printf("Attempted to exit from a non-existent thread %d\n", thread_id());
		return;
	}

	// set state to exited
	if (current->state != STATE_DEAD) current->state = STATE_EXITED;

	// TODO: only free the stack upon exiting (i guess??)
	if (current->stack && current->live_stack) {
		free(current->stack);
		current->live_stack = false;
	}

	// run next thread
	struct thread * next_thread = scheduler->dequeue();

	// if no more next thread
	if (next_thread == NULL) {
		ut369_exit(exit_code);
	}

	thread_switch(next_thread);


}

/* Clean-up logic to unload the threading system. Used by ut369.c. You may 
 * assume all threads are either freed or in the zombie state when this is 
 * called.
 */
void
thread_end(void)
{
	for (int i = 0; i < THREAD_MAX_THREADS; i++) {
		
		if (thread_storage[i] != NULL) {
			struct thread * curr = thread_storage[i];

			// // TODO: i changed this code to the free_thread(curr) code.... should be okay
			// if (curr->stack && curr->live_stack) {
			// 	free(curr->stack);
			// 	curr->stack = NULL;
			// }

			// free(curr);
			free_thread(curr);
			free_thread_id(curr);
		}
	}

	assert(thread_counter == 0);
}

/**************************************************************************
 * Preemptive threads: Refer to ut369.h for the detailed descriptions of 
 *                     the functions you need to implement. 
 **************************************************************************/

Tid
thread_wait(Tid tid, int *exit_code)
{
	// This is a placeholder implementation for cooperative threads.
	// It will not work once you start preemptive threads. Do not change
	// this for A2, but definitely change it for A3.
	
	if (tid == thread_id()) {
		return THREAD_INVALID;
	}

	// If thread does not exist, return error
	struct thread * target = thread_get(tid);
	if (target == NULL) {
		return THREAD_INVALID;
	}

	// Continue to yield to the thread until its no longer runnable
	while (thread_runnable(tid)) {
		int ret = thread_yield(tid);
		assert(ret == tid);
	}

	// Clean up all resources used by this thread, and make its tid available
	thread_destroy(target);

	// Unused for now
	(void)exit_code;
	return 0;
}

Tid
thread_sleep(fifo_queue_t *queue)
{
	/* TBD */
	(void)queue;
	return THREAD_TODO;
}

/* When the 'all' parameter is 1, wake up all threads waiting in the queue.
 * returns whether a thread was woken up on not. 
 */
int
thread_wakeup(fifo_queue_t *queue, int all)
{
	(void)queue;
	(void)all;

	int wasWoken = 0;

	while (queue_count(queue) > 0) {
		struct thread * curr = queue_pop(queue);

		assert(curr != NULL);

		if (curr->state == STATE_SLEEPING) {
			curr->state = STATE_RUNNABLE;
			scheduler->enqueue(curr);
			wasWoken = 1;

			if (!all) {
				return 1;
			}
		}
	}

	return wasWoken;
}

struct lock {
	/* ... fill this in ... */
};

struct lock *
lock_create()
{
	struct lock *lock = malloc(sizeof(struct lock));
	/* TBD */
	return lock;
}

void
lock_destroy(struct lock *lock)
{
	assert(lock != NULL);
	/* TBD */
	free(lock);
}

void
lock_acquire(struct lock *lock)
{
	assert(lock != NULL);
	/* TBD */
}

void
lock_release(struct lock *lock)
{
	assert(lock != NULL);
	/* TBD */
}

int generate_thread_id(struct thread * thread_ptr) {
	assert(thread_ptr != NULL);
	for (int i = 0; i < THREAD_MAX_THREADS; i++) {
		if (thread_storage[i] == NULL) {
			thread_storage[i] = thread_ptr;
			thread_ptr->id = i;
			increase_thread_count();
			return i;
		}
	}
	return THREAD_NOMORE;
}

int free_thread_id(struct thread * thread_ptr) {
	for (int i = 0; i < THREAD_MAX_THREADS; i++) {
		if (thread_storage[i] == thread_ptr) {
			thread_storage[i] = NULL;
			decrease_thread_count();
			return i;
		}
	}
	return -1;
}

int use_thread_id(struct thread * thread_ptr, int id) {
	// invalid id because out of range
	if (id >= THREAD_MAX_THREADS || id < 0) {
		return -1;
	}
	// this id already used
	if (thread_storage[id] != NULL) {
		return -1;
	}
	thread_storage[id] = thread_ptr;
	thread_ptr->id = id;
	return id;
}

void increase_thread_count() {
	thread_counter++;
}

void decrease_thread_count() {
	thread_counter--;
}

void free_thread(struct thread * t) {
	if (t->stack && t->live_stack) {
		free(t->stack);
		t->stack = NULL;
		t->live_stack = false;
	}
	free(t);
}

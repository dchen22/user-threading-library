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
static bool is_thread_waiting_on(struct thread *waiter, struct thread *target, bool *visited);
static bool would_sleep_cause_deadlock(struct thread *current, fifo_queue_t *queue);

/**************************************************************************
 * Cooperative threads: Refer to ut369.h and this file for the detailed 
 *                      descriptions of the functions you need to implement. 
 **************************************************************************/

/* Initialize the thread subsystem */
void thread_init(void) {
	// turn off interrupts
	int enabled = interrupt_off();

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
	thread0->sleepingQueue = queue_create(THREAD_MAX_THREADS);
	thread0->waiters = queue_create(THREAD_MAX_THREADS);
	thread0->lateWaiterCanSucceed = true;
	thread0->numReapers = 0;

	// scheduler->enqueue(thread0);
	increase_thread_count();
	
	// current thread is thread 0
	current_thread = thread0;  

	// reset interrupt state
	interrupt_set(enabled);
}

/* Returns the tid of the current running thread. */
Tid thread_id(void) {
	// turn off interrupts
	int enabled = interrupt_off();

	if (current_thread == NULL) {
		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_INVALID;
	}

	// reset interrupt state
	interrupt_set(enabled);

	return current_thread->id;
}
 
 /* Return the thread structure of the thread with identifier tid, or NULL if 
  * does not exist. Used by thread_yield and thread_wait's placeholder 
  * implementation.
  */
static struct thread * thread_get(Tid tid) {
	return thread_storage[tid];
}

 
 /* Return whether the thread with identifier tid is runnable.
* Used by thread_yield and thread_wait's placeholder implementation
*/
static bool thread_runnable(Tid tid) {
	// turn off interrupts
	int enabled = interrupt_off();

	if (tid < 0 || tid >= THREAD_MAX_THREADS || thread_storage[tid] == NULL) {
		// reset interrupt state
		interrupt_set(enabled);

		return false;
	}

	// reset interrupt state
	interrupt_set(enabled);

	return ((thread_storage[tid])->state == STATE_RUNNABLE || thread_storage[tid]->state == STATE_RUNNING);
}

/* Context switch to the next thread. Used by thread_yield. */
static void thread_switch(struct thread *next) {
	// turn off interrupts
	int enabled = interrupt_off();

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

	// reset interrupt state
	interrupt_set(enabled);

}


/* Voluntarily pauses the execution of current thread and invokes scheduler
* to switch to another thread.
*/
Tid thread_yield(Tid want_tid) {
	// turn off interrupts
	int enabled = interrupt_off();

	struct thread *yielding_thread = thread_get(thread_id());
	struct thread *next_thread;

	if (want_tid == THREAD_ANY) {
		next_thread = scheduler->dequeue();
		if (next_thread == NULL) {
			// reset interrupt state
		 	interrupt_set(enabled);

			return THREAD_NONE;
		}
	} else {
		if (want_tid == yielding_thread->id) {
			// reset interrupt state
			interrupt_set(enabled);

			return yielding_thread->id; // Already running, no need to yield
		}

		next_thread = scheduler->remove(want_tid);

		if (next_thread == NULL) {
			// reset interrupt state
			interrupt_set(enabled);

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
	thread_switch(next_thread); // TODO: reenable interrupts before this thread switch, and disable again after maybe?

	// printf("back to %d\n", yielding_thread->id);
	assert(next_thread != NULL);

	// reset interrupt state
	interrupt_set(enabled);

	return id_of_next_thread;
}
 

/* Fully clean up a thread structure and make its tid available for reuse.
* Used by thread_wait's placeholder implementation
*/
static void thread_destroy(struct thread * dead) {
	// turn off interrupts
	int enabled = interrupt_off();

	assert(dead != NULL);

	scheduler->remove(dead->id);

	free_thread(dead);
	free_thread_id(dead);

	// reset interrupt state
	interrupt_set(enabled);

	(void)dead;
}

/* New thread starts by calling thread_stub. The arguments to thread_stub are
* the thread_main() function, and one argument to the thread_main() function. 
*/
static void thread_stub(int (*thread_main)(void *), void *arg) {

	interrupt_on();

	int ret = thread_main(arg); // call thread_main() function with arg

	thread_exit(ret);
}

Tid thread_create(int (*fn)(void *), void *parg) {
	// turn off interrupts
	int enabled = interrupt_off();

	// create new thread pointer
	struct thread * thread_ptr = malloc(sizeof(struct thread));
	if (thread_ptr == NULL) {
		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_NOMEMORY;
	}
	
	// check for too many threads
	if (generate_thread_id(thread_ptr) == THREAD_NOMORE) {
		// printf("too many threads (%d)\n", thread_counter);
		free_thread_id(thread_ptr);
		free(thread_ptr);

		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_NOMORE;
	}

	// now allocate stack
	// need up to extra 16 bytes to align stack	
	void * stack = malloc(THREAD_MIN_STACK + 16);		// DO NOT FORGET TO FREE

	// no space for stack
	if (stack == NULL) {
		free_thread_id(thread_ptr);
		free(thread_ptr);

		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_NOMEMORY;
	}

	thread_ptr->stack = stack;
	// set to runnable
	thread_ptr->state = STATE_RUNNABLE;

	thread_ptr->sleepingQueue = queue_create(THREAD_MAX_THREADS);
	thread_ptr->waiters = queue_create(THREAD_MAX_THREADS);
	thread_ptr->lateWaiterCanSucceed = true;
	thread_ptr->numReapers = 0;
	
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

		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_NOMORE;
	}

	// reset interrupt state
	interrupt_set(enabled);

	return thread_ptr->id;
}

Tid thread_kill(Tid tid) {
	// turn off interrupts
	int enabled = interrupt_off();

	if (tid == thread_id() || tid < 0 || tid > THREAD_MAX_THREADS-1) {
		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_INVALID;
	}
	struct thread * target_thread = thread_get(tid);
	if (target_thread == NULL) {
		// reset interrupt state
		interrupt_set(enabled);

		return THREAD_INVALID;
	}

	// if it has already exited, succeed with no effect
	if (target_thread->state == STATE_EXITED) {
		// reset interrupt state
		interrupt_set(enabled);

		return tid;
	}

	target_thread->context.uc_mcontext.gregs[REG_RIP] = (uintptr_t)thread_exit;	// next time the killed thread runs, it should exit 
	// TODO: remove this line maybe? we can probably just store exit code in exit_code member explicitly instead of this REG_RDI bs
	target_thread->context.uc_mcontext.gregs[REG_RDI] = THREAD_KILLED;	// exit with exit code THREAD_KILLED 
	target_thread->exit_code = THREAD_KILLED;	// exit code here as well i guess

	// if executed on sleeping thread, sleeping thread should be removed from waiting queue,
	// placed in runnable state and placed on the ready queue
	// TODO: do a sanity check over the code to ensure only thread_sleep() can cause thread to gain state_sleeping 
	if (target_thread->state == STATE_SLEEPING) {
		struct thread * wokenUp = queue_remove(target_thread->sleepingQueue, tid);	// remove from waiting queue
		assert(wokenUp == target_thread);
		scheduler->enqueue(target_thread);	// add to ready queue		
	}

	target_thread->state = STATE_RUNNABLE;	// allow this thread to be run again

	// reset interrupt state
	interrupt_set(enabled);

	return tid;
}

// Zombie = exited thread (I think)
void thread_exit(int exit_code) {
	
	// turn off interrupts
	int enabled = interrupt_off();

	if (thread_id() == 128) {
		exit_code--;
		exit_code++;
	}

	// printf("thread exit called\n");

	// we must free current thread
	struct thread * current = thread_get(thread_id());

	if (current == NULL) {
		// printf("Attempted to exit from a non-existent thread %d\n", thread_id());
		// reset interrupt state
		interrupt_set(enabled);

		return;
	}

	// set state to exited
	// if (current->state != STATE_DEAD) 
	current->state = STATE_EXITED;
	current->exit_code = exit_code;
	// printf("THREAD EXIT exit code = %d\n", exit_code);

	if (current->stack && current->live_stack) {
		free(current->stack);
		current->live_stack = false;
	}

	// if we exit and there are threads already waiting, then no new threads can start waiting
	if (queue_count(current->waiters) > 0) {
		current->lateWaiterCanSucceed = false;
	}

	// wake up any threads waiting on this one
	thread_wakeup(current->waiters, 1);

	// run next thread
	struct thread * next_thread = scheduler->dequeue();

	// if no more next thread
	if (next_thread == NULL) {
		ut369_exit(exit_code);
	}

	thread_switch(next_thread);

	// reset interrupt state
	interrupt_set(enabled);

	
}

/* Clean-up logic to unload the threading system. Used by ut369.c. You may 
* assume all threads are either freed or in the zombie state when this is 
* called.
*/
void thread_end(void) {
	// turn off interrupts
	int enabled = interrupt_off();

	for (int i = 0; i < THREAD_MAX_THREADS; i++) {
		
		if (thread_storage[i] != NULL) {
			struct thread * curr = thread_storage[i];

			free_thread(curr);
			free_thread_id(curr);
		}
	}

	assert(thread_counter == 0);

	// reset interrupt state
	interrupt_set(enabled);
}

/**************************************************************************
 * Preemptive threads: Refer to ut369.h for the detailed descriptions of 
 *                     the functions you need to implement. 
 **************************************************************************/

// TODO: exited threads with no waiters should be destroyed once a thread comes and waits for it, I think
// how do we destroy a thread?
Tid thread_wait(Tid tid, int *exit_code) {
	// turn off interrupts
	int enabled = interrupt_off();

	if (tid == 128) {
		tid--;
		tid++;
	}

	if (tid < 0 || tid >= THREAD_MAX_THREADS || thread_get(tid) == NULL || tid == thread_id()) {
		// reset interrupt state
		interrupt_set(enabled);
		return THREAD_INVALID;
	}

	struct thread * target = thread_get(tid);	// already checked for nullness

	Tid targetid = target->id;

	// we become one of the reapers
	target->numReapers++;

	if (target->state != STATE_EXITED) {
		
		thread_sleep(target->waiters);

		// put target's exit status into exit code
		if (exit_code != NULL) {
			*exit_code = target->exit_code;
		}

		// TODO: if we are the last reaper, destroy target
		if (target->numReapers == 1) {
			thread_destroy(target);
		} else {
			// one less reaper
			target->numReapers--;
		}

		

		// reset interrupt state
		interrupt_set(enabled);
		return targetid;
	} else {	// target has exited, we are a late waiter
		// check if target is not waited for (so we can wait for it successfully)
		if (target->lateWaiterCanSucceed) {
			// put target's exit status into exit code
			if (exit_code != NULL) {
				*exit_code = target->exit_code;
			}

			thread_destroy(target);

			// reset interrupt state
			interrupt_set(enabled);
			return targetid;
		} else {
			// reset interrupt state
			interrupt_set(enabled);
			return THREAD_INVALID;
		}
	}

	// // if target has already exited and another thread is waiting on it, thread_wait() must FAIL
	// if (target->state == STATE_EXITED && !target->lateWaiterCanSucceed) {
		
	// 	// reset interrupt state
	// 	interrupt_set(enabled);
	// 	return THREAD_INVALID;
	// } else if (target->state == STATE_EXITED) {	// no one else was waiting on it

	// 	// put target's exit status into exit code
	// 	if (exit_code != NULL) {
	// 		*exit_code = target->exit_code;
	// 	}

	// 	// unintr_printf("destroying %d\n", target->id);
	// 	thread_destroy(target);	// TODO: is this all we have to do?

	// 	// reset interrupt state
	// 	interrupt_set(enabled);

	// 	return tid;
	// }

	// // put calling thread to sleep
	// // put calling thread on wait queue of target thread 
	// thread_sleep(target->waiters);

	// // put target's exit status into exit code
	// if (exit_code != NULL) {
	// 	*exit_code = target->exit_code;
	// 	// printf("second one\n");
	// }

	// // reset interrupt state
	// interrupt_set(enabled);

	// return tid;
}

/* Check if 'waiter' thread is waiting on 'target' thread (directly or indirectly).
 * Uses visited array to prevent infinite loops in circular dependency detection.
 */
static bool is_thread_waiting_on(struct thread *waiter, struct thread *target, bool *visited) {
	if (waiter == NULL || target == NULL) {
		return false;
	}

	// Prevent infinite loops
	if (visited[waiter->id]) {
		return false;
	}
	visited[waiter->id] = true;

	// If waiter is not sleeping, it's not waiting on anything
	if (waiter->state != STATE_SLEEPING || waiter->sleepingQueue == NULL) {
		return false;
	}

	fifo_queue_t *queue = waiter->sleepingQueue;

	// Check if waiter is directly waiting on target's waiters queue (thread_wait case)
	if (queue == target->waiters) {
		return true;
	}

	// Check if the queue has an owner
	struct thread *queue_owner = (struct thread *)queue_get_owner(queue);
	if (queue_owner != NULL && queue_owner != waiter) {
		// If the queue owner is the target, then waiter is waiting on target (via lock ownership)
		if (queue_owner == target) {
			return true;
		}
		// Recursively check if the queue owner is waiting on target
		if (is_thread_waiting_on(queue_owner, target, visited)) {
			return true;
		}
	}

	return false;
}

/* Check if sleeping on the given queue would cause a deadlock.
 * A deadlock occurs if the queue owner (or any thread in its dependency chain)
 * is waiting on the current thread.
 */
static bool would_sleep_cause_deadlock(struct thread *current, fifo_queue_t *queue) {
	if (queue == NULL || current == NULL) {
		return false;
	}

	// Check if this queue is owned by a thread
	struct thread *queue_owner = (struct thread *)queue_get_owner(queue);
	if (queue_owner == NULL) {
		// No owner means no deadlock via ownership chain
		// But we should still check if this is a thread's waiters queue
		// and if that thread is waiting on us
		for (int i = 0; i < THREAD_MAX_THREADS; i++) {
			if (thread_storage[i] != NULL && thread_storage[i]->waiters == queue) {
				struct thread *target = thread_storage[i];
				bool visited[THREAD_MAX_THREADS] = {false};
				if (is_thread_waiting_on(target, current, visited)) {
					return true;
				}
			}
		}
		return false;
	}

	// If the queue owner is the current thread, that's a deadlock
	if (queue_owner == current) {
		return true;
	}

	// Check if the queue owner (or any thread in its dependency chain) is waiting on current thread
	bool visited[THREAD_MAX_THREADS] = {false};
	return is_thread_waiting_on(queue_owner, current, visited);
}

Tid thread_sleep(fifo_queue_t *queue) {
	// turn off interrupts
	int enabled = interrupt_off();

	assert(enabled == 0); // interrupts should be off entering this function

	if (queue == NULL) {
		// reset interrupt state
		interrupt_set(enabled);
		return THREAD_INVALID;
	}

	struct thread *yielding_thread = thread_get(thread_id()); 
	assert(yielding_thread != NULL);

	// Check for deadlock before attempting to sleep
	if (would_sleep_cause_deadlock(yielding_thread, queue)) {
		// reset interrupt state
		interrupt_set(enabled);
		return THREAD_DEADLOCK;
	}

	struct thread *next_thread = scheduler->dequeue();	// grab next thread

	if (next_thread == NULL) {
		// reset interrupt state
		interrupt_set(enabled);
		return THREAD_NONE;
	}


	// Save the current context
	getcontext(&(yielding_thread->context));

	yielding_thread->state = STATE_SLEEPING;
	
	// DEBUG
	if (yielding_thread->inQueue) {
		int o = 0;
		o--;
	}

	queue_push(queue, yielding_thread);	// put this thread on the wait queue
	yielding_thread->sleepingQueue = queue; // keep track of which queue this thread is sleeping in

	// now run next thread as usual

	// make sure it is runnable
	if (thread_runnable(next_thread->id)) {
		next_thread->state = STATE_RUNNING;
	}
	
	int id_of_next_thread = next_thread->id; // in case we free next_thread during the switch
	thread_switch(next_thread); // TODO: reenable interrupts before this thread switch, and disable again after maybe?

	// TODO: since we sleep current (yielding) thread, will we ever return here after thread switch?

	assert(next_thread != NULL);

	// reset interrupt state
	interrupt_set(enabled);

	return id_of_next_thread;
}

/* When the 'all' parameter is 1, wake up all threads waiting in the queue.
* returns whether a thread was woken up on not. 
*/
int thread_wakeup(fifo_queue_t *queue, int all) {
	// turn off interrupts
	int enabled = interrupt_off();
	assert(enabled == 0); // interrupts should be off entering this function

	if (queue == NULL || queue_count(queue) == 0) { 
		// reset interrupt state
		interrupt_set(enabled);
		return 0;
	}

	(void)queue;
	(void)all;

	int wasWoken = 0;

	while (queue_count(queue) > 0) {
		struct thread * curr = queue_pop(queue);

		assert(curr != NULL);
		assert(curr->state == STATE_SLEEPING);

		curr->sleepingQueue = NULL;	// thread is no longer sleeping in any waiting queue
		curr->state = STATE_RUNNABLE;
		scheduler->enqueue(curr);	// put this thread on the running queue
		wasWoken += 1;

		if (!all) {
			// reset interrupt state
			interrupt_set(enabled);

			return 1;
		}
	}

	// reset interrupt state
	interrupt_set(enabled);

	return wasWoken;
}

struct lock {
	int held; // 0 => available, 1 => held
	struct thread * lockHolder;
	fifo_queue_t * waitingOnLock;
};

struct lock * lock_create() {
	// turn off interrupts
	int enabled = interrupt_off();

	struct lock *lock = malloc(sizeof(struct lock));
	lock->held = 0; // available
	lock->waitingOnLock = queue_create(THREAD_MAX_THREADS);

	// reset interrupt state
	interrupt_set(enabled);
	return lock;
}

void
lock_destroy(struct lock *lock)
{
	// turn off interrupts
	int enabled = interrupt_off();

	assert(lock != NULL);
	// TODO: check that no condition variables are associated with this lock 
	free(lock);

	// reset interrupt state
	interrupt_set(enabled);
}

int
lock_acquire(struct lock *lock)
{
	// turn off interrupts
	int enabled = interrupt_off();

	assert(lock != NULL);

	struct thread * currentThread = thread_get(thread_id());

	// if the lock is held, this thread sleeps
	if (lock->held == 1) {
		// add this thread to the queue of threads waiting for the lock
		assert(!currentThread->inQueue);
		// queue_push(lock->waitingOnLock, currentThread);

		while (lock->held == 1) {
			int potentialFailure = thread_sleep(lock->waitingOnLock);
			if (potentialFailure == THREAD_DEADLOCK 
				|| potentialFailure == THREAD_NONE 
				|| potentialFailure == THREAD_INVALID) {
					// reset interrupt state
					interrupt_set(enabled);
					return potentialFailure;
			}
		}
		
	}

	// update lock flag
	lock->held = 1;

	// set lockHolder of lock
	lock->lockHolder = current_thread;
	// set owner of lock queue
	queue_set_owner(lock->waitingOnLock, &current_thread);

	// reset interrupt state
	interrupt_set(enabled);

	return 0;
}

void
lock_release(struct lock *lock)
{
	// turn off interrupts
	int enabled = interrupt_off();

	assert(lock != NULL);
	assert(thread_get(thread_id()) == lock->lockHolder); // releaser should also be the owner
	
	lock->held = 0;

	thread_wakeup(lock->waitingOnLock, 0);

	// reset interrupt state
	interrupt_set(enabled);
}


struct cv {
	struct lock * lock_ptr;
	fifo_queue_t * waitingOnCV;
};

struct cv *
cv_create(struct lock *lock)
{
	// turn off interrupts 
	int enabled = interrupt_off();

	struct cv *cv;
	assert(lock != NULL);
	cv = malloc(sizeof(struct cv));
	
	// initialize cv members
	cv->lock_ptr = lock;
	cv->waitingOnCV = queue_create(THREAD_MAX_THREADS);

	// reset interrupt state
	interrupt_set(enabled);

	return cv;
}

void
cv_destroy(struct cv *cv)
{
	// turn off interrupts 
	int enabled = interrupt_off();

	assert(cv);
	assert(queue_count(cv->waitingOnCV) == 0);
	
	// TODO: why do we have to explicitly remove cv's association with its lock? isn't freeing enough?

	free(cv);

	// reset interrupt state
	interrupt_set(enabled);
}

int
cv_wait(struct cv *cv)
{
	// turn off interrupts 
	int enabled = interrupt_off();

	assert(cv != NULL);
	assert(cv->lock_ptr->lockHolder == thread_get(thread_id()));	// ensure waiter is the owner of the lock

	lock_release(cv->lock_ptr);
	int potentialFailure = thread_sleep(cv->waitingOnCV);
	if (potentialFailure == THREAD_DEADLOCK 
		|| potentialFailure == THREAD_NONE 
		|| potentialFailure == THREAD_INVALID) {
			// reset interrupt state
			interrupt_set(enabled);
			return potentialFailure;
	}
	lock_acquire(cv->lock_ptr);

	// reset interrupt state
	interrupt_set(enabled);

	return 0;
}

void cv_signal(struct cv *cv)
{
	// turn off interrupts 
	int enabled = interrupt_off();

	assert(cv != NULL);
	thread_wakeup(cv->waitingOnCV, 0);

	// reset interrupt state
	interrupt_set(enabled);
}

void cv_broadcast(struct cv *cv)
{
	// turn off interrupts 
	int enabled = interrupt_off();

	assert(cv != NULL);
	thread_wakeup(cv->waitingOnCV, 1);

	// reset interrupt state
	interrupt_set(enabled);
}



int generate_thread_id(struct thread * thread_ptr) {
	// turn off interrupts
	int enabled = interrupt_off();

	assert(thread_ptr != NULL);
	for (int i = 0; i < THREAD_MAX_THREADS; i++) {
		if (thread_storage[i] == NULL) {
			thread_storage[i] = thread_ptr;
			thread_ptr->id = i;
			increase_thread_count();

			// reset interrupt state
			interrupt_set(enabled);

			return i;
		}
	}

	// reset interrupt state
	interrupt_set(enabled);

	return THREAD_NOMORE;
}

int free_thread_id(struct thread * thread_ptr) {
	// turn off interrupts
	int enabled = interrupt_off();

	for (int i = 0; i < THREAD_MAX_THREADS; i++) {
		if (thread_storage[i] == thread_ptr) {
			thread_storage[i] = NULL;
			decrease_thread_count();

			// reset interrupt state
			interrupt_set(enabled);

			return i;
		}
	}

	// reset interrupt state
	interrupt_set(enabled);

	return -1;
}

int use_thread_id(struct thread * thread_ptr, int id) {
	// turn off interrupts
	int enabled = interrupt_off();

	// invalid id because out of range
	if (id >= THREAD_MAX_THREADS || id < 0) {
		// reset interrupt state
		interrupt_set(enabled);

		return -1;
	}
	// this id already used
	if (thread_storage[id] != NULL) {
		// reset interrupt state
		interrupt_set(enabled);

		return -1;
	}
	thread_storage[id] = thread_ptr;
	thread_ptr->id = id;

	// reset interrupt state
	interrupt_set(enabled);

	return id;
}

void increase_thread_count() {
	// turn off interrupts
	int enabled = interrupt_off();

	thread_counter++;

	// reset interrupt state
	interrupt_set(enabled);
}

void decrease_thread_count() {
	// turn off interrupts
	int enabled = interrupt_off();

	thread_counter--;

	// reset interrupt state
	interrupt_set(enabled);
}

void free_thread(struct thread * t) {
	// turn off interrupts
	int enabled = interrupt_off();

	if (t->stack && t->live_stack) {
		free(t->stack);
		t->stack = NULL;
		t->live_stack = false;
	}
	free(t);

	// reset interrupt state
	interrupt_set(enabled);
}
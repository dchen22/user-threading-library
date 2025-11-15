/*
 * thread.h
 *
 * Definition of the thread structure and internal helper functions.
 * 
 * You may add more declarations/definitions in this file.
 */

#ifndef _THREAD_H_
#define _THREAD_H_

#include "ut369.h"
#include <stdbool.h>
#include <ucontext.h>

enum {
    STATE_RUNNABLE = 0,  
    STATE_RUNNING = 1,   
    STATE_BLOCKED = 2,
    STATE_SLEEPING = 3,   
    STATE_EXITED = 4,
    STATE_DEAD = 5,
    STATE_REAPED = 6
};

struct thread {
    Tid id;
    bool inQueue;
    struct thread * ahead;
    struct thread * behind;
    void * stack;
    struct ucontext_t context;
    int state;
    int (*fn)(void *);
    void * parg;
    bool live_stack; // does the stack still need to be freed?

    /* TODO: add thread members here */


};

// functions defined in thread.c
void thread_init(void);
void thread_end(void);

// functions defined in ut369.c
void ut369_exit(int exit_code);


#endif /* _THREAD_H_ */

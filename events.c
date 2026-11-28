#include "memory.h"
#include "events.h"
#include "windowmgr.h"
#include "tasks.h"

bool events_active = false;

event_t *first_event = NULL;

// events processing queue
#define EVENT_PROC_QUEUE_SIZE 32

int event_proc_taskid;
static event_t *event_proc_queue_buf[EVENT_PROC_QUEUE_SIZE];
static kqueue_t event_proc_queue = { .buffer = &event_proc_queue_buf, .elem_size = sizeof(event_t*), .capacity = EVENT_PROC_QUEUE_SIZE, .head = 0, .tail = 0 };

// wraps at ~25 days
extern uint32_t timer_i;

static inline int event_time_until(event_t *event) {
    return (int)(event->time - timer_i);
}

event_t *events_add(int delta, void (*callback)(void *msg), void *msg, int taskid) {
    if(!events_active) {
        events_active = true;
    }
    
    event_t *event = kmalloc(sizeof(event_t));
    if(!event) return NULL;
    event->time = timer_i + delta;
    event->callback = callback;
    event->task = taskid;
    event->task_uid = (taskid >= 0) ? gettasks()[taskid].task_uid : 0;
    event->msg = msg;
    event->prev = NULL;
    event->next = NULL;

    // find place for it

    // If no first event, this is it
    if(first_event == NULL) {
        first_event = event;
        return event;
    }

    // If sooner than first, put this as first
    if(event_time_until(event) < event_time_until(first_event)) {
        event->next = first_event;
        first_event->prev = event;
        first_event = event;
        return event;
    }

    // If sooner than next, put this as next 
    event_t *e = first_event;
    while(e->next != NULL) {
        if(event_time_until(event) < event_time_until(e->next)) {
            event->next = e->next;
            if(event->next)
                event->next->prev = event;
            event->prev = e;
            e->next = event;
            return event;
        }
        e = e->next;
    }

    // Otherwise, last
    e->next = event;
    event->prev = e;
    return event;
}

void event_fire(event_t *event) {
    if(event->callback == NULL) return;

    if(event->task >= 0) {
        task_state_t *task = &gettasks()[event->task];
        if(!task->enabled) {
            debug_writestr("Event is from an ended task\n");
            return;
        }

        if(task->task_uid != event->task_uid) return;
        uint32_t args[1] = { (uint32_t)event->msg };
        task_queue_subroutine(task, E_EVENT, (uint32_t)(event->callback), args, 1);
    } else {
        // call function as kernel if task is -1
        event->callback(event->msg);
    }
}

static void event_unlink(event_t *e) {
    if(e->prev) e->prev->next = e->next;
    else first_event = e->next;
    if(e->next) e->next->prev = e->prev;
    e->prev = e->next = NULL;
}

void events_check() {
    if(!events_active) return;

    while(first_event != NULL) {
        
        if(event_time_until(first_event) <= 0) {
            // skip if task is ended
            if(first_event->task >= 0
            && !gettasks()[first_event->task].enabled) {
                debug_writestr("Event is from an ended task\n");
                event_t *e = first_event;
                event_unlink(e);
                kfree(e);
                continue;
            }

            event_t *e = first_event;
            event_unlink(e);
            kqueue_push(&event_proc_queue, &e);
            task_resume(&gettasks()[event_proc_taskid]);
            task_interrupt_set(event_proc_taskid, true);
        } else {
            return;
        }
    }
}

void event_remove(event_t *event) {
    event_unlink(event);
    kfree(event);
}

void event_thread_main() {
    event_proc_taskid = get_current_task();
    while(true) {
        event_t *event;
        if(!kqueue_pop(&event_proc_queue, &event)) { // queue is empty            
            task_pause(get_current_task_state(), PAUSE_KTHREAD);
            kernel_yield();
            continue;
        }

        event_fire(event);
        kfree(event);

        if(kqueue_count(&event_proc_queue) > 0)
            kernel_yield_if_blocking();
    }
}

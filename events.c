#include "memory.h"
#include "events.h"
#include "windowmgr.h"
#include "tasks.h"

bool events_active = false;

// events queue
event_t *first_event = NULL;

// wraps at ~25 days
extern uint32_t timer_i;

static inline int event_time_until(event_t *event) {
    return (int)(event->time - timer_i);
}

event_t *events_add(int delta, void (*callback)(void *regs, void *msg), void *msg, int taskid) {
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

void event_fire(registers_t *regs, event_t *event) {
    if(event->callback == NULL) return;

    if(event->task >= 0) {
        task_state_t *task = &gettasks()[event->task];
        if(task->task_uid != event->task_uid) return;
        uint32_t args[1] = { (uint32_t)event->msg };
        task_queue_subroutine(task, E_EVENT, (uint32_t)(event->callback), args, 1);
        task_interrupt_set(event->task, true);
    } else {
        // call function as kernel if task is -1
        (*(void(*)(void*,void*))event->callback)((void*)regs, event->msg);
    }
}

static void event_unlink(event_t *e) {
    if(e->prev) e->prev->next = e->next;
    else first_event = e->next;
    if(e->next) e->next->prev = e->prev;
    e->prev = e->next = NULL;
}

void events_check(registers_t *regs) {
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
            event_fire(regs, e);

            kfree(e);
        } else {
            return;
        }
    }
}

void event_remove(event_t *event) {
    event_unlink(event);
    kfree(event);
}

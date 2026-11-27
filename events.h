#ifndef EVENTS_H
#define EVENTS_H

#include <stddef.h>
#include "registers_t.h"

typedef struct event_t {
    uint32_t time;
    void *msg;
    struct event_t *prev;
    struct event_t *next;
    void *callback;
    int task;
    uint32_t task_uid;
} __attribute__((packed)) event_t;

event_t *events_add(int delta, void (*callback)(void *regs, void *msg), void *msg, int taskid);
void events_check(registers_t *regs);
void event_remove(event_t *event);

#endif
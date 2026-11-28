#ifndef EVENTS_H
#define EVENTS_H

#include <stddef.h>
#include "registers_t.h"

typedef struct event_t {
    uint32_t time;
    void *msg;
    struct event_t *prev;
    struct event_t *next;
    void (*callback)(void *msg);
    int task;
    uint32_t task_uid;
} __attribute__((packed)) event_t;

void event_thread_main();
event_t *events_add(int delta, void (*callback)(void *msg), void *msg, int taskid);
void events_check();
void event_remove(event_t *event);

#endif
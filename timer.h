#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>
#include <stdbool.h>

#include "kobj.h"
#include "events.h"

typedef struct timer_t {
    kobj_inst_t *port;
    int period; // ticks, 0 for one shot
    int missed; // missed events (e.g. set a flag already set)
    event_t *pending; // pending event or NULL for unarmed
} timer_t;

kobj_handle_t timer_create(process_t *process, kobj_inst_t *port, int delta, bool repeat);
void timer_stop(kobj_inst_t *inst);
void timer_free_inst(kobj_inst_t *inst);

#endif

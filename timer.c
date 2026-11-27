#include "timer.h"
#include "msg.h"
#include "windowmgr.h"

// runs from irq
static void timer_callback(void *regs, void *msg) {
   (void)regs;
   kobj_inst_t *inst = msg;
   timer_t *timer = inst->data;
   msg_port_t *port = timer->port->data;

   // signal
   if(!port->closed) {
      int r = port_signal(port, MSG_SIGNAL_TIMER);
      if(!r) {
         timer->missed++;
      } else if(r < 0) {
         debug_printf("timer: signal error %i\n", r);
      }
   }

   if(port->closed || !timer->period) {
      timer->pending = NULL;
      return;
   }

   timer->pending = events_add(timer->period, &timer_callback, inst, -1);
}

kobj_handle_t timer_create(process_t *process, kobj_inst_t *port, int delta, bool repeat) {
   if(delta <= 0)
      return -1;

   timer_t *timer = (timer_t*)kmalloc(sizeof(timer_t));
   if(!timer)
      return -1;

   timer->period = repeat ? delta : 0;
   timer->missed = 0;
   timer->port = NULL;
   timer->pending = NULL;

   // create kobj
   kobj_inst_t *inst = create_kobj_inst(KOBJ_TIMER, timer);
   if(!inst) {
      kfree(timer);
      return -1;
   }
   kobj_handle_t h = process_acquire_kobj(process, inst, KOBJ_RIGHT_SAME);
   if(h < 0) {
      free_kobj_inst(inst);
      return -1;
   }

   // automatically armed (for now)
   event_t *event = events_add(delta, &timer_callback, inst, -1);
   if(!event) {
      process_release_kobj(process, h);
      return -1;
   }

   timer->port = port;
   timer->pending = event;
   kobj_add_ref(port);
   
   return h;
}

void timer_stop(kobj_inst_t *inst) {
   timer_t *timer = inst->data;
   if(!timer->pending) return;
   debug_printf("removing pending\n");
   event_remove(timer->pending);
   timer->pending = NULL;
}

void timer_free_inst(kobj_inst_t *inst) {
   timer_t *timer = inst->data;
   if(timer->port)
      kobj_release_ref(timer->port);
   kfree(timer);
}

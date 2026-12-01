#include "fpu.h"
#include "cpu.h"
#include "windowmgr.h"
#include "memory.h"

static bool enabled = false;
static int fpu_owner = -1;
static uint8_t *zero_block;

void fpu_enable() {
   uint32_t cr0 = read_cr0();
   zero_block = kmalloc(512);
   if(!zero_block) {
      debug_printf("FPU init malloc failed\n");
      return;
   }
   memset(zero_block, 0, 512);

   enabled = true;
   cr0 &= ~(0x4); // enable FPU
   cr0 |= (0x2 | 0x8 | 0x20); // enable MP + TS + NE (first use interrupts)
   set_cr0(cr0);
}

// signal task switch to cpu
void fpu_task_switch(task_state_t *task) {
   if(task->task_id == fpu_owner) {
      set_cr0(read_cr0()&(~0x8)); // clear
      return;
   }
   set_cr0(read_cr0()|0x8); // set flag
}

void fpu_save(task_state_t *task) {
   if(!task->fpu_save) return;
   asm volatile("fxsave (%0)" :: "r" (task->fpu_save) : "memory");
}

void fpu_restore(task_state_t *task) {
   if(!task->fpu_save) return;
   asm volatile("fxrstor (%0)" :: "r" (task->fpu_save) : "memory");
}

void fpu_save_routine(task_state_t *task) {
   if(!task->fpu_save) return;
   if(!task->routine_return_fpu_save) {
      task->routine_return_fpu_save = kmalloc(512);
      if(!task->routine_return_fpu_save) return;
   }
   asm volatile("fxsave (%0)" :: "r" (task->routine_return_fpu_save) : "memory");
   fpu_init();
}

void fpu_restore_routine(task_state_t *task) {
   if(!task->routine_return_fpu_save) return;
   asm volatile("fxrstor (%0)" :: "r" (task->routine_return_fpu_save) : "memory");
}

static void fpu_restore_zero() {
   asm volatile("fxrstor (%0)" :: "r" (zero_block) : "memory");
}

void fpu_init() {
   asm volatile("fninit"); // reset
}

// handle exception 7
bool fpu_handler() {
   if(!enabled || !(read_cr0() & 0x8)) return false;
   
   set_cr0(read_cr0()&(~0x8)); // clear flag

   task_state_t *task = get_current_task_state();
   // save state
   if(fpu_owner != task->task_id) {
      if(fpu_owner >= 0) {
         task_state_t *owner = &gettasks()[fpu_owner];
         fpu_save(owner);
      }

      int old_owner = fpu_owner;
      fpu_owner = task->task_id;
      // restore or init current task state
      if(!task->fpu_save) {
         task->fpu_save = kmalloc(512); // lazy alloc
         if(!task->fpu_save) {
            debug_printf("Couldn't handle FPU save - no memory\n");
            fpu_owner = old_owner;
            return false;
         }
         fpu_restore_zero();
         fpu_init();
      } else {
         fpu_restore(task);
      }
   }

   return true;
}

void fpu_cleanup(task_state_t *task) {
   if(task->fpu_save)
      kfree(task->fpu_save);
   if(task->routine_return_fpu_save)
      kfree(task->routine_return_fpu_save);
   if(task->task_id == fpu_owner)
      fpu_owner = -1;
}

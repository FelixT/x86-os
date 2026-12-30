#include "tasks.h"
#include "window.h"
#include "windowmgr.h"
#include "paging.h"
#include "events.h"
#include "fs.h"
#include "shared.h"
#include "msg.h"
#include "ksync.h"
#include "futex.h"
#include "cpu.h"
#include "gdt.h"
#include "fpu.h"

task_state_t *tasks;
static int saved_task = -1; // task at start of interrupt
static int next_task = -1; // next task to switch to after interrupt (-1 for yield, -2 for no switch)
int current_task = -1;
bool switching = false; // preemptive multitasking

uint32_t process_uid_counter = 1;
uint32_t task_uid_counter = 1;
uint32_t task_event_counter = 0; // incremented on start/end

static vm_region_range_t vm_ranges[] = {
   [VM_KOBJ] = { .start = VM_START, .end = VM_END },
   [VM_HEAP] = { .start = V_HEAP_START, .end = V_HEAP_END },
   [VM_WINDOW] = { .start = VM_START, .end = VM_END },
   [VM_CHECKCMD] = { .start = VM_START, .end = VM_END }
};

// can be swapped to after interrupt finishes
bool task_can_be_swapped_to(int index) {
   if(index < 0 || index >= TOTAL_TASKS)
      return false;
   if(!tasks[index].enabled || tasks[index].paused)
      return false;
   return true;
}

// set task to switch to after interrupt
bool task_interrupt_set(int taskid, bool replace) {
   if(taskid == -1) {
      // yield
      if(next_task == -2 || replace) {
         next_task = -1;
         return true;
      }
      return false;
   }

   if(!task_can_be_swapped_to(taskid))
      return false;
   if(next_task == -2 || replace) {
      //debug_printf("warning: overwriting next task from %i to %i\n", current_task, taskid);
      next_task = taskid;
      return true;
   }
   return false;
}

// called at start of interrupt
void task_interrupt_save() {
   saved_task = current_task;
   next_task = -2; // none (ie keep current)
}

// do task switch after interrupt
void task_interrupt_complete(registers_t *regs) {
   if(!switching) return;
   if(next_task == -2 || current_task != saved_task) {
      // task_interrupt_set never called or task already switched (ie software interrupt)
      // don't need to do anything
      return;
   }

   bool int_kernel = !(regs->cs & 3); // interrupted kernel

   bool yield = next_task == -1;
   task_state_t *next_task_state = task_can_be_swapped_to(next_task) ? &tasks[next_task] : NULL;
   if(!yield && !next_task_state) {
      if(int_kernel || task_can_be_swapped_to(current_task)) return;
      yield = true; // current task can't be swapped to
   }

   if(int_kernel) {
      if(yield)
         kernel_yield_parking();
      else
         kernel_yield_to_parking(next_task);
      return; // returns here when this task is resumed
   }

   if(yield)
      switch_task(regs, true);
   else
      switch_from_user(regs, next_task);
}

process_t *create_process(uint32_t entry, uint32_t size, bool privileged) {
   process_t *process = kmalloc(sizeof(process_t));
   if(!process) return NULL;
   process->uid = process_uid_counter++;
   process->prog_entry = entry;
   process->prog_size = size;
   process->privileged = privileged;
   process->vmem_start = 0;
   process->vmem_end = 0;
   process->page_dir = page_get_kernel_pagedir(); // default to kernel pagedir
   process->window = -1;
   for(int i = 0; i < 3; i++)
      process->stdio[i] = -1;
   for(int i = 0; i < PROCESS_MAX_KOBJ; i++)
      process->kobj[i] = NULL;
   process->kobj_count = 0;
   strcpy(process->exe_path, "");
   process->no_threads = 0;
   for(int i = 0; i < MAX_TASK_THREADS; i++)
      process->threads[i] = NULL;
   process->heap_start = 0;
   process->heap_end = 0;
   process->vm_space = (vm_space_t){.dir = process->page_dir, .user = true, .start = 0x1000, .end = V_KERNEL_START, .regions = NULL, .no_allocated = 0};
   process->msg_func = NULL;
   process->msg_notify_pending = false;
   process->obj_inst = NULL; // lazy allocated

   return process;
}

static bool create_task_stacks(task_state_t *task) {
   // lazy allocated stacks
   if(!task->stack_base) {
      paddr_t stack = page_alloc(TASK_STACK_SIZE - 0x1000); // don't need to allocate physical memory for page guard
      if(!stack) {
         debug_printf("couldn't allocate stack for task %i\n", task->task_id);
         return false;
      }
      task->stack_base = (uint32_t)stack;
   }
   if(!task->kernel_stack_top) {
      void *kernel_stack = kmalloc(KSTACK_SIZE); // do need to allocate physical memory for page guard (currently)
      if(!kernel_stack) {
         debug_printf("couldn't allocate kernel stack for task %i\n", task->task_id);
         return false;
      }
      task->kernel_stack_top = (uint32_t)kernel_stack + KSTACK_SIZE;
   }
   return true;
}

// returns thread no
int create_task_entry(int index, uint32_t entry, uint32_t size, bool privileged, process_t *process) {
   if(!create_task_stacks(&tasks[index]))
      return -1;
   memset(kmem_virt(tasks[index].stack_base), 0, TASK_STACK_SIZE - 0x1000); // clear stack

   kqueue_init(&tasks[index].event_queue, &tasks[index].event_buf, EVENT_QUEUE_SIZE, sizeof(task_event_t));

   int thread_no = -1;
   if(process == NULL) {
      // launching new process with main thread
      tasks[index].process = create_process(entry, size, privileged);
      thread_no = 0;
      tasks[index].process->threads[thread_no] = &tasks[index];
   } else {
      // launching new thread of existing process
      for(int i = 0; i < MAX_TASK_THREADS; i++) {
         if(process->threads[i] != NULL) continue;
         thread_no = i;
         break;
      }
      if(thread_no == -1) {
         debug_printf("process %u hit maximum number of threads\n", process->uid);
         return -1;
      }
      tasks[index].process = process;
      process->threads[thread_no] = &tasks[index];
   }

   tasks[index].task_id = index;
   tasks[index].task_uid = task_uid_counter++;
   tasks[index].enabled = false;
   tasks[index].paused = false;
   tasks[index].pause_reason = PAUSE_NONE;
   tasks[index].wake_pending = false;
   tasks[index].crashed = false;
   tasks[index].kill_pending = false;
   tasks[index].routine = E_NONE;
   tasks[index].checkcmd_buffer = NULL;
   tasks[index].in_syscall = false;
   tasks[index].mutex = NULL;
   tasks[index].mutex_next_waiter = NULL;
   tasks[index].owned_mutexes = NULL;
   tasks[index].kernel_esp = 0;
   tasks[index].ticks = 0;
   tasks[index].allow_irq = false;
   tasks[index].fpu_save = NULL;
   tasks[index].routine_return_fpu_save = NULL;
   
   tasks[index].registers.eip = entry;
   tasks[index].process->no_threads++;
   return thread_no;
}

// map task's user stack into its process page dir and set up the kernel stack guard
// (kernel stack is in heap so already mapped to kernel)
bool task_map_stack(task_state_t *task, int thread_no) {
   page_dir_entry_t *dir = task->process->page_dir;
   task->v_stack_start = V_STACKS_START + thread_no*TASK_STACK_SIZE;

   if(!process_alloc_vm_at(task->process, VM_STACK, task->v_stack_start, TASK_STACK_SIZE, VM_FLAG_WRITE, NULL)) // reserves the region - todo: dynamic sizing
      return false;

   // setup program stack, already mallocd by create_task_entry, vmap to V_STACK_START for main thread
   for(uint32_t i = 1; i < TASK_STACK_SIZE/0x1000; i++) {
      if(!map(dir, task->stack_base + (i-1)*0x1000, task->v_stack_start + i*0x1000, 1, 1, 0)) {
         debug_printf("task_map_stack: couldn't map stack for task %i\n", task->task_id);
         for(uint32_t j = 1; j < i; j++)
            unmap(dir, task->v_stack_start + j*0x1000);
         process_unmap_vm(task->process, task->v_stack_start);
         return false;
      }
   }

   // kernel stack guard - unmap from heap
   unmap(dir, task->kernel_stack_top - KSTACK_SIZE);

   uint32_t v_stack_top = task->v_stack_start + TASK_STACK_SIZE;
   task->registers.ebp = v_stack_top;
   task->registers.useresp = v_stack_top;
   return true;
}

static void task_unmap_stack(task_state_t *task) {
   page_dir_entry_t *dir = task->process->page_dir;
   for(uint32_t i = 1; i < TASK_STACK_SIZE/0x1000; i++)
      unmap(dir, task->v_stack_start + i*0x1000);

   process_unmap_vm(task->process, task->v_stack_start);
}

bool setup_task_window(int index, bool focus, bool minimised) {
   task_state_t *task = &tasks[index];
   process_t *process = task->process;

   int window = windowmgr_add();
   if(window < 0) return false;

   if(focus) {
      windowmgr_focus_swap(NULL);
      setSelectedWindowIndex(window);
      window_draw_outline(getWindow(window), false);
   }

   if(minimised)
      getWindow(window)->minimised = true;

   process->window = window;
   return true;
}

bool setup_task_init(int index) {
   task_state_t *task = &tasks[index];

   // note: tasks created here are always main thread
   if(!task_map_stack(task, 0))
      return false;

   task->registers.ds = USR_DATA_SEG | 3;
   task->registers.cs = USR_CODE_SEG | 3;
   task->registers.eflags = 0x202; // interrupts enabled
   task->registers.ss = USR_DATA_SEG | 3;
   
   task_event_counter++;
   return true;
}

static void process_detach_obj(process_t *process, int exit_code);
static void process_set_main_thread(process_t *process);

// undo create_task_entry (launch/init failed)
void task_discard_entry(int index) {
   tasks[index].reserved = false;
   process_t *process = tasks[index].process;
   if(!process) return;

   process_free_vm(process); // elf prog pages & regions
   if(process->page_dir != page_get_kernel_pagedir())
      free_page_dir(process->page_dir);
   process_detach_obj(process, END_STATUS_CREATE_FAILED);
   kfree(process);
   tasks[index].process = NULL;
}

bool task_exists() {
   for(int i = 0; i < TOTAL_TASKS; i++) {
      if(tasks[i].enabled && !tasks[i].paused) return true;
   }
   return false;
}

int get_free_task_index() {
   for(int i = 0; i < TOTAL_TASKS; i++)
      if(!tasks[i].enabled && !tasks[i].reserved && i != current_task) {
         tasks[i].reserved = true;
         return i;
      }
      
   return -1;
}

void task_unreserve(int task) {
   if(task < 0 || task >= TOTAL_TASKS) return;
   tasks[task].reserved = false;
}

void freeze_task(int index) {
   // program has crashed
   if(index < 0 || index >= TOTAL_TASKS) return;
   if(!tasks[index].enabled) {
      debug_printf("Task %u already ended\n", index);
      return;
   }

   task_reset_windows(index);

   task_pause(&tasks[index], PAUSE_CRASH);
   tasks[index].crashed = true;
}

void task_reset_windows(int task) {
   // remove funcs from all associated windows
   int taskw = tasks[task].process->window;
   if(taskw >= 0 && taskw < getWindowCount() && !getWindow(taskw)->closed) {
      gui_window_t *window = getWindow(taskw);

      if(window->scrollbar) {
         window->scrollbar->visible = false;
         window->scrollbar->return_func = NULL;
      }
      if(window->read_task >= 0) // notify window read_task of eof (mirrors window_close)
         fs_read_window_callback(window, true);
      window_resetfuncs(window);
      strcpy(window->title, "KTerm");
      window_draw_outline(window, true);
      for(int i = 0; i < window->child_count; i++) {
         gui_window_t *child = (gui_window_t*)window->children[i];
         if(!child || child->closed) continue;
         if(child->read_task >= 0)
            fs_read_window_callback(child, true);
         window_resetfuncs(child);
         strcpy(child->title, "KTerm");
         window_draw_outline(child, true);
      }
   }
}

static void cleanup_checkcmd_args(process_t *process, char *buffer) {
   if(buffer)
      process_unmap_vm(process, (uint32_t)buffer); // also frees the buffer
}

static void free_event_queue(task_state_t *task) {
   task_event_t *event;
   while((event = kqueue_peek(&task->event_queue))) {
      if(event->type == E_CHECKCMD)
         cleanup_checkcmd_args(task->process, (char*)event->args[0]);
      kqueue_drop(&task->event_queue);
   }
}

static void end_process(process_t *process, int status) {
   task_state_t *main_thread = process->threads[0];
   task_reset_windows(main_thread->task_id);

   // free kernel objs
   process_release_kobjs(process);

   // switch pagedir before freeing
   if(process->page_dir == page_get_current())
      swap_pagedir(page_get_kernel_pagedir());

   process_free_vm(process);

   free_page_dir(process->page_dir);

   process_detach_obj(process, status);

   // free process
   kfree(process);
}

static end_result_t end_task_helper(task_state_t *task, int status, bool child) {
   int index = task->task_id;
   if(!task->enabled) {
      debug_printf("Task %u already ended\n", index);
      return END_DONE;
   }

   if(task->kernel_esp) {
      if(is_kthread(task)) {
         debug_printf("Can't end kthread %i\n", index);
         return END_FAILED;
      } else {
         task->kill_pending = true; // usermode parked in kernel, wait until end of syscall
         task->pending_kill_status = status;
         return END_DEFERRED;
      }
   }

   if(task->routine != E_NONE) {
      debug_printf("Task was in routine %i\n", task->routine);
      if(task->routine == E_CHECKCMD)
         cleanup_checkcmd_args(task->process, task->checkcmd_buffer);
      task->checkcmd_buffer = NULL;
   }

   if(task->in_syscall)
      debug_printf("Task was in syscall %i\n", task->syscall_no);

   task->enabled = false;

   // release held mutexes, remove task from any waiter queues
   ksync_cleanup_task(task);

   // free futex waiters
   futex_cleanup_task(task);

   // free task event queue
   free_event_queue(task);

   // release saved fpu state
   fpu_cleanup(task);

   if(task->process->threads[0] == task) {
      // main thread, terminate entire process

      // kill other threads
      int remaining_threads = 0;
      if(task->process->no_threads - 1 > 0)
         debug_printf("Ending %i other threads of process\n", task->process->no_threads - 1);
      for(int i = 1; i < MAX_TASK_THREADS; i++) {
         task_state_t *thread = task->process->threads[i];
         if(!thread) continue;
         if(end_task_helper(thread, status, true) != END_DONE) {
            task->process->threads[i] = NULL;
            task->process->threads[remaining_threads++] = thread;
         } else {
            // ended
            thread->process = NULL;
         }
      }

      if(!remaining_threads) {
         if(task->process->window >= 0) {
            char buf[64];
            snprintf(buf, 64, "<Process ended (%i)>\n", status);
            process_write_to_window(task->process, buf, true);
         }
         end_process(task->process, status);
      } else {
         debug_printf("%i threads couldn't be ended\n", remaining_threads);
         task->process->no_threads--; // this (main) thread
         process_set_main_thread(task->process);
      }
      task->process = NULL;
   } else {
      task_unmap_stack(task);

      // reclaim slot from process threads
      for(int i = 0; i < MAX_TASK_THREADS; i++) {
         if(task->process->threads[i] != task) continue;
         task->process->threads[i] = NULL;
         task->process->no_threads--;
         break;
      }
   }

   task->reserved = false;
   task->routine = E_NONE;

   // current task ended, switch away after syscall
   if(!child && !get_current_task_state()->enabled)
      task_interrupt_set(-1, true);

   task_event_counter++;

   return END_DONE;
}

// status < 0 are kernel statuses
end_result_t end_task(int index, int status) {
   if(index < 0 || index >= TOTAL_TASKS) return END_FAILED;
   if(index == 0) {
      debug_printf("Can't kill idle process\n");
      return END_FAILED;
   }
   task_state_t *task = &gettasks()[index];
   if(task->crashed) status = END_STATUS_KILLED_CRASHED; // overrides other statuses

   return end_task_helper(task, status, false);
}

void tasks_alloc() {
   tasks = kmalloc(sizeof(task_state_t) * TOTAL_TASKS);
   for(int i = 0; i < TOTAL_TASKS; i++) {
      tasks[i].enabled = false;
      tasks[i].reserved = false;
      tasks[i].process = NULL;
      tasks[i].kernel_stack_top = 0; // stacks are lazy allocated when index is first claimed in create_task_entry and persist end_task
      tasks[i].stack_base = 0;
   }
}

// kernel process to launch elf process. doesn't enable
int tasks_launch_elf(char *path, int argc, char **args, bool focus, bool minimised) {
   int fsize;
   uint8_t *prog = fs_read_file_kernel(path, &fsize);
   if(!prog) {
      gui_writestr("Not found\n", 0);
      return -1;
   }
   msg_handle_t root = {.handle = -1};
   int index = process_spawn_elf(prog, fsize, argc, args, 0, NULL, root, NULL, 0, focus, minimised);
   kfree(prog);
   return index;
}

// void _start(int argc, char **args, int handle_count, handle_t *handles, handle_t root)
static bool task_push_args(task_state_t *task, char **args, int argc, handle_t *handles, int handle_c, handle_t root) {
   // check total size of args doesn't exceed stack size
   uint32_t required = sizeof(char*) * (argc+1) + sizeof(handle_t) * handle_c + 6*sizeof(uint32_t) + 2*15;
   for(int i = 0; i < argc; i++)
      required += strlen(args[i]) + 1;
   if(task->registers.useresp - required < task->v_stack_start + 0x1000)
      return false;

   // switch to tasks page dir to push args to stack
   page_dir_entry_t *saved_dir = page_get_current();
   swap_pagedir(task->process->page_dir);

   // push args values to stack
   uint32_t args_addr = 0;
   if(argc > 0) {
      char **uargs = kmalloc((argc+1) * sizeof(char*));
      if(!uargs) {
         swap_pagedir(saved_dir);
         return false;
      }
      for(int i = 0; i < argc; i++) {
         task->registers.useresp -= strlen(args[i])+1;
         strcpy((char*)task->registers.useresp, args[i]);
         uargs[i] = (char*)task->registers.useresp;
      }
      uargs[argc] = NULL; // trailing null arg
   
      // push args itself to stack
      int args_size = sizeof(char*) * (argc+1);
      task->registers.useresp -= args_size;
      task->registers.useresp &= ~0xF; // write array at 16 byte align
      args_addr = task->registers.useresp;
      memcpy((void*)args_addr, uargs, args_size);
      kfree(uargs);
   }

   // push handles to stack
   int handles_size = sizeof(handle_t) * handle_c;
   task->registers.useresp -= handles_size;
   task->registers.useresp &= ~0xF;
   uint32_t handles_addr = task->registers.useresp;
   memcpy((void*)handles_addr, handles, handles_size);

   task->registers.useresp -= 4;
   ((uint32_t*)task->registers.useresp)[0] = root;
   task->registers.useresp -= 4;
   ((uint32_t*)task->registers.useresp)[0] = handles_addr;
   task->registers.useresp -= 4;
   ((uint32_t*)task->registers.useresp)[0] = handle_c;
   task->registers.useresp -= 4;
   ((uint32_t*)task->registers.useresp)[0] = args_addr;
   task->registers.useresp -= 4;
   ((uint32_t*)task->registers.useresp)[0] = argc;
   task->registers.useresp -= 4;
   ((uint32_t*)task->registers.useresp)[0] = 0; // ret address - task crashes

   swap_pagedir(saved_dir);
   return true;
}

// spawn new elf process (caller must enable)
int process_spawn_elf(uint8_t *prog, int size, int argc, char **args, int handle_count, msg_handle_t *handles, msg_handle_t root, process_t *parent, uint32_t flags, bool focus, bool minimised) {
   int index = elf_setup(prog, size);
   if(index < 0)
      return -1;

   // launch with window
   if(!(flags & LAUNCH_NO_WINDOW)) {
      if(!setup_task_window(index, focus, minimised)) {
         task_abort_setup(index);
         return -1;
      }
   }
   
   task_state_t *task = &gettasks()[index];

   handle_t *new_handles = NULL;
   if(handle_count > 0) {
      // copy handles
      new_handles = kmalloc(sizeof(handle_t)*handle_count);
      if(!new_handles) {
         task_abort_setup(index);
         return -1;
      }

      for(int i = 0; i < handle_count; i++) {
         handle_t h = process_copy_kobj(parent, task->process, handles[i].handle, handles[i].rights);
         if(h < 0) {
            debug_printf("process_spawn_elf: failed to copy handle %i (index %i)\n", handles[i].handle, i);
            task_abort_setup(index);
            kfree(new_handles);
            return -1;
         }
         new_handles[i] = h;
      }
   }

   handle_t new_root;
   if(root.handle != -1) {
      new_root = process_copy_kobj(parent, task->process, root.handle, root.rights);
      if(new_root < 0) {
         debug_printf("process_spawn_elf: failed to copy root handle\n");
         task_abort_setup(index);
         kfree(new_handles);
         return -1;
      }
   } else {
      // create root dir at /
      new_root = fs_open_root(task->process, FS_RIGHTS_RW);
      if(new_root < 0) {
         debug_printf("process_spawn_elf: failed to create root handle\n");
         task_abort_setup(index);
         kfree(new_handles);
         return -1;
      }
   }

   bool pushed_args = task_push_args(task, args, argc, new_handles, handle_count, new_root);
   kfree(new_handles);
   if(!pushed_args) {
      debug_printf("process_spawn_elf: pushing args failed: %i args %i handles\n", argc, handle_count);
      task_abort_setup(index);
      return -1;
   }

   return index;
}

// abort & cleanup tasks_setup_elf
void task_abort_setup(int index) {
   tasks[index].enabled = true; // must be enabled for end_task
   if(end_task(index, END_STATUS_CREATE_FAILED) == END_FAILED)
      return;
}

static void idle_thread_main() {
   while(true) {
      if(!kernel_yield()) { // no other tasks to run
         tasks[0].allow_irq = true;
         asm volatile("sti; hlt; cli" ::: "memory");
         tasks[0].allow_irq = false;
      }
   }
}

extern tss_t tss_start;
extern void resume_kernel(uint32_t esp);

void tasks_init() {
   // enable preemptive multitasking

   // launch idle process
   task_state_t *idle = &tasks[0];
   idle->reserved = false;

   LAUNCH_KTHREAD(&idle_thread_main, false); // task 0
   current_task = 0;
   switching = true;

   tss_start.esp0 = idle->kernel_stack_top;
   uint32_t esp = idle->kernel_esp;
   idle->kernel_esp = 0;
   resume_kernel(esp); // immediately launch
}

static inline bool task_resumable(task_state_t *task, bool resume_kernel) {
   return task->enabled && !task->paused && (resume_kernel || !task->kernel_esp);
}

static int find_next_task(bool resume_kernel) {
   // find next enabled task (round robin)
   int task = current_task;
   for(int i = 0; i < TOTAL_TASKS; i++) {
      task = (task + 1) % TOTAL_TASKS;
      if(task != 0 && task_resumable(&tasks[task], resume_kernel))
         return task;
   }
   return 0; // idle
}

void switch_task(registers_t *regs, bool resume) {
   if(!switching)
      return;

   int old_task = current_task;

   current_task = find_next_task(resume);

   task_state_t *task = get_current_task_state();
   if(task->process->page_dir != page_get_current())
      swap_pagedir(task->process->page_dir);

   if(old_task != current_task) {
      tss_start.esp0 = tasks[current_task].kernel_stack_top;
      fpu_task_switch(task);

      // save registers
      tasks[old_task].registers = *regs;

      // restore registers
      *regs = tasks[current_task].registers;
   }

   if(tasks[current_task].kernel_esp) {
      uint32_t esp = tasks[current_task].kernel_esp;
      tasks[current_task].kernel_esp = 0;
      resume_kernel(esp); // yield to instead? (allow resume)
      return; // never hit
   }
}

bool switch_to_task(int index, registers_t *regs) {
   if(index < 0 || index >= TOTAL_TASKS) {
      debug_printf("Invalid task %i\n", index);
      return false;
   }

   if(!tasks[index].enabled) {
      debug_printf("Task switch failed: task %i is unavailable\n", index);
      return false;
   }
   if(tasks[index].paused) {
      debug_printf("Task switch failed: task %i is paused\n", index);
      return false;
   }
   if(tasks[index].kernel_esp) {
      debug_printf("Task switch failed: task %i is in kernel\n", index);
      return false;
   }

   int old_task = current_task;

   current_task = index;

   // swap page
   if(page_get_current() != get_current_task_pagedir())
      swap_pagedir(get_current_task_pagedir());

   if(current_task != old_task) {
      tss_start.esp0 = tasks[current_task].kernel_stack_top;
      fpu_task_switch(&tasks[current_task]);

      // save registers
      tasks[old_task].registers = *regs;

      // restore registers
      *regs = tasks[current_task].registers;
   }

   return true;
}

// switch away from task interrupted in user mode - discards its kernel stack
void switch_from_user(registers_t *regs, int index) {
   task_state_t *next = &tasks[index];
   tasks[current_task].registers = *regs;
   current_task = index;
   tss_start.esp0 = next->kernel_stack_top;
   fpu_task_switch(next);
   if(next->process->page_dir != page_get_current())
      swap_pagedir(next->process->page_dir);

   if(next->kernel_esp) {
      uint32_t esp = next->kernel_esp;
      next->kernel_esp = 0;
      resume_kernel(esp); // doesn't return
   }
   *regs = next->registers;
}

static bool can_park(void) {
   // check that current_task is in syscall (ie not irq)
   // sanity check current kstack matches current_task's kstack
   if(!switching || current_task < 0 || !tasks[current_task].in_syscall || tasks[current_task].allow_irq)
      return false;
   uint32_t esp = read_esp();
   uint32_t top = tasks[current_task].kernel_stack_top;
   return esp > top - KSTACK_SIZE && esp <= top;
}

extern void yield_to_user(registers_t *regs, uint32_t *old_esp);
extern void yield_to_kernel(uint32_t esp, uint32_t *old_esp);

bool kernel_yield_to_parking(int next_index) {
   task_state_t *cur = get_current_task_state();
   if(next_index < 0 || next_index >= TOTAL_TASKS || next_index == cur->task_id) return false;
   if(!task_resumable(&tasks[next_index], true)) return false;

   task_state_t *next = &tasks[next_index];

   int parked_saved = saved_task, parked_next = next_task;

   current_task = next_index;
   tss_start.esp0 = next->kernel_stack_top;
   fpu_task_switch(next);
   
   if(next->process->page_dir != page_get_current())
      swap_pagedir(next->process->page_dir);
   
   if(!next->kernel_esp) {
      // run any routines queued while task was parked
      task_execute_queued_subroutine(&next->registers, next_index);
      if(next->crashed) { // execute_subroutine failed, task crashed
         // undo swap
         current_task = cur->task_id;
         tss_start.esp0 = cur->kernel_stack_top;
         fpu_task_switch(cur);
         if(cur->process->page_dir != page_get_current())
            swap_pagedir(cur->process->page_dir);
         return false; // no yield
      }

      // copy next tasks registers into stack
      registers_t *frame = (registers_t*)(next->kernel_stack_top - sizeof(registers_t));
      *frame = next->registers;
      // iret into it immediately
      yield_to_user(frame, &cur->kernel_esp);
   } else {
      uint32_t esp = next->kernel_esp;
      next->kernel_esp = 0;
      yield_to_kernel(esp, &cur->kernel_esp);
   }

   // resumed
   saved_task = parked_saved;
   next_task = parked_next;

   return true;
}

// yield to specific task
bool kernel_yield_to(int next_index) {
   if(!can_park()) return false;
   return kernel_yield_to_parking(next_index);
}

bool kernel_yield_parking() {
   int next = find_next_task(true);
   while(next >= 0) {
      if(!kernel_yield_to_parking(next)) {
         int next2 = find_next_task(true);
         if(next == next2) return false;
         next = next2;
         continue; // may have crashed while attempting to resume/execute queued routine
      }
      return true;
   }
   return false;
}

bool kernel_yield() {
   if(!can_park()) return false;
   return kernel_yield_parking();
}

void kernel_block() {
   if(!kernel_yield()) {
      debug_printf("kernel_block: can't park task %i\n", current_task);
      kernel_panic();
   }
}

// let pending irqs run on the current task stack
void kernel_yield_if_blocking() {
   if(!can_park()) return;
   task_state_t *task = get_current_task_state();
   // irqs run with their own saved/next tasks so save task's
   int outer_saved = saved_task, outer_next = next_task;
   task->allow_irq = true;
   asm volatile("sti; nop; cli" ::: "memory"); // 'nop' needed as sti only takes effect after following op
   task->allow_irq = false;
   saved_task = outer_saved;
   next_task = outer_next;
}

void end_kthread(int task) {
   if(!tasks[task].in_syscall) return;
   tasks[task].enabled = false;
   tasks[task].reserved = false;
   if(tasks[task].process) {
      kfree(tasks[task].process);
      tasks[task].process = NULL;
   }
   if(task == current_task) {
      if(!kernel_yield()) {
         debug_printf("end_kthread failed\n");
         kernel_panic();
      }
   }
}

void kthread_exit() {
   end_kthread(current_task);
   kernel_panic();
}

bool launch_kthread(void *func, char *name, bool run) {
   int index = get_free_task_index();
   if(index == -1) {
      debug_printf("No free tasks\n");
      return false;
   }

   // create task + process entry
   // kthreads use kernel page dir
   if(create_task_entry(index, 0, 0, true, NULL) < 0) {
      task_unreserve(index);
      return false;
   }
   
   task_state_t *task = &gettasks()[index];
   task->in_syscall = true; // kthreads are always in kernel/'syscall' (ie not in irq)
   strcpy(task->process->exe_path, name);

   // setup stack (see resume_kernel)
   // ebx, esi, edi, ebp start at 0
   memset((void*)(task->kernel_stack_top - sizeof(uint32_t)*6), 0, sizeof(uint32_t)*4);
   ((uint32_t*)task->kernel_stack_top)[-2] = (uint32_t)func; // ret into this function
   ((uint32_t*)task->kernel_stack_top)[-1] = (uint32_t)kthread_exit; // called when func rets

   task->kernel_esp = task->kernel_stack_top - sizeof(uint32_t)*6;
   task->enabled = true;

   // launch into it immediately... or just let scheduler do its work
   if(run)
      kernel_yield_to(index);
   return true;
}

bool is_kthread(task_state_t *task) {
   return task->in_syscall && task->process && task->process->page_dir == page_get_kernel_pagedir();
}

task_state_t *gettasks() {
   return &tasks[0];
}

int get_current_task_window() {
   return tasks[current_task].process->window;
}

int get_task_window(int task) {
   return tasks[task].process->window;
}

int get_current_task() {
   return current_task;
}

task_state_t *get_current_task_state() {
   return &tasks[current_task];
}

process_t *get_current_process() {
   return get_current_task_state()->process;
}

page_dir_entry_t *get_current_task_pagedir() {
   return get_current_task_state()->process->page_dir;
}

int get_task_from_window(int windowIndex) {
   if(windowIndex < 0) return -1;
   for(int i = 0; i < TOTAL_TASKS; i++) {
      task_state_t *task = &tasks[i];
      if(!task->enabled) continue;
      if(task->process->window == windowIndex) {
         return task->process->threads[0] ? task->process->threads[0]->task_id : i; // main thread
      } else {
         if(task->process->window < 0) continue;
         gui_window_t *searchWindow = getWindow(windowIndex);
         gui_window_t *mainWindow = getWindow(task->process->window);
         if(!mainWindow || mainWindow->closed) continue;
         // check children of window
         for(int x = 0; x < mainWindow->child_count; x++) {
            gui_window_t *child = mainWindow->children[x];
            if(child != NULL && child->state != NULL) // dialog
               continue;
            if(child == searchWindow)
               return task->process->threads[0] ? task->process->threads[0]->task_id : i; // main thread
         }
      }
   }
   return -1;
}

bool task_execute_subroutine(registers_t *regs, task_event_type_t type, uint32_t addr, uint32_t *args, int argc) {
   if(argc > TASK_EVENT_MAX_ARGS) {
      debug_printf("task_execute_subroutine called with too many args\n");
      kernel_panic();
   }

   // construct stack frame
   uint32_t frame[TASK_EVENT_MAX_ARGS+1];

   // push unused return address to stack
   frame[0] = regs->eip;

   // push arguments to stack
   for(int i = 0; i < argc; i++)
      frame[i+1] = args[i];

   int size = 4*(argc+1);
   if(copy_to_task(current_task, (void*)(regs->useresp - size), (void*)frame, size) != size) {
      debug_printf("task_execute_subroutine: copying args failed\n");
      return false;
   }
   
   task_state_t *task = get_current_task_state();
   // save fpu state
   fpu_save_routine(task);

   task->routine = type;
   task->checkcmd_buffer = type == E_CHECKCMD ? (void*)args[0] : NULL;

   // save registers
   task->routine_return_regs = *regs;

   regs->useresp -= size;

   // simulate JMP

   // update eip to func addr
   regs->eip = addr;

   return true;
}

void task_pause(task_state_t *task, task_pause_reason_t reason) {
   task->paused = true;
   task->pause_reason = reason;
}

void task_resume(task_state_t *task) {
   task->paused = false;
   task->pause_reason = PAUSE_NONE;
}

static bool task_unsnooze(task_state_t *task) {
   // wake from snooze
   if(!task->paused || task->pause_reason != PAUSE_SNOOZE) return false;
   task_resume(task);
   return true;
}

void task_wake(task_state_t *task) {
   // wake from snooze, or latch for the next snooze
   if(!task_unsnooze(task))
      task->wake_pending = true;
}

bool task_execute_queued_subroutine(void *regs, int taskid) {
   // check events queue

   task_state_t *task = &tasks[taskid];
   // wait until task_subroutine_end to call this function if in routine
   if(task->routine != E_NONE || task->crashed)
      return false;

   while(true) {
      task_event_t *event = kqueue_peek(&task->event_queue);
      if(!event)
         return false; // queue is empty

      // skip stale msgs to avoid extra wakeups
      // if flags are set the notification isn't skipped
      // matches call_msg_func
      handle_t conn_h = event->args[0]; // 0 = port signal (never stale)
      uint32_t flags = event->args[1];
      bool stale = event->type == E_MSG && conn_h && !flags && msg_notif_is_stale(task, conn_h);
      if(!stale) {
         if(!switch_to_task(taskid, regs)) return false;
         if(!task_execute_subroutine(regs, event->type, event->addr, event->args, event->argc)) {
            crash_task(14, NULL, taskid);
            return false;
         }
      }

      kqueue_drop(&task->event_queue);
      msg_retry_notifications(task->process); // free'd queue entry so check for dropped messages

      if(!stale) return true;
   }
}

bool task_queue_subroutine(task_state_t *task, task_event_type_t type, uint32_t addr, uint32_t *args, int argc) {
   if(!task->enabled) {
      debug_printf("Couldn't queue routine for task %i - task is disabled\n", task->task_id);
      return false;
   }

   if(argc > TASK_EVENT_MAX_ARGS) {
      debug_printf("task_queue_subroutine: exceeded event max args\n");
      return false;
   }

   task_unsnooze(task);

   // coalesce scroll and hover events
   if(type == E_HOVER || type == E_SCROLL || type == E_DRAGGED) {
      // check last event
      task_event_t *existing = kqueue_last(&task->event_queue);
      if(existing && existing->addr == addr && existing->type == type
      && existing->args[argc-1] == args[argc-1]) { // only batch for same window
         if(type == E_SCROLL && existing->argc == 3 && argc == 3) {
            existing->args[0] += args[0]; // delta
            existing->args[1] = args[1];  // offset
            existing->args[2] = args[2];
         } else {
            // replace hover/drag coords
            memcpy(existing->args, args, sizeof(uint32_t)*argc);
            existing->argc = argc;
         }
         return true;
      }
   } else if(type == E_MSG && argc == 2) {
      // coalesce msg events, args are (conn_h, flags)
      for(int i = 0; i < kqueue_count(&task->event_queue); i++) {
         task_event_t *existing = kqueue_at(&task->event_queue, i);
         if(existing->addr != addr) continue;
         if(existing->type != type || existing->argc != 2) continue;
         if(existing->args[0] != args[0]) continue; // only coalesce msgs on same conn
         existing->args[1] |= args[1]; // OR together flags
         return true;
      }
   }

   
   // add to event queue
   task_event_t *event = kqueue_reserve(&task->event_queue);
   if(!event) {
      debug_printf("Task %i hit maximum event queue size with event type %i\n", task->task_id, type);
      return false;
   }
   event->type = type;
   event->addr = addr;
   memcpy(event->args, args, sizeof(uint32_t)*argc);
   event->argc = argc;

   return true;
}

bool task_call_subroutine(registers_t *regs, task_state_t *task, task_event_type_t type, uint32_t addr, uint32_t *args, int argc) {

   // call subroutine immediately, switching to task
   
   if(!task->enabled) {
      debug_printf("Task %i is ended, exiting subroutine", task->task_id);
      return false;
   }
   
   task_unsnooze(task);

   if(task->paused || task->routine != E_NONE || task->kernel_esp) {
      return task_queue_subroutine(task, type, addr, args, argc);
   }

   if(!switch_to_task(task->task_id, regs)) {
      return false;
   }

   // if the thread has no queued events, launch into routine immediately
   // otherwise just wait for queued event
   task_event_t *event = kqueue_peek(&task->event_queue);
   if(event) {
      debug_printf("Not in routine but queue has content\n");
      bool queued = task_queue_subroutine(task, type, addr, args, argc);
      if(!task_execute_queued_subroutine(regs, current_task) && task->crashed)
         switch_task(regs, false);
      return queued;
   }

   if(!task_execute_subroutine(regs, type, addr, args, argc)) {
      crash_task(14, regs, task->task_id);
      return false;
   }

   return true;
}

void task_subroutine_end(registers_t *regs) {
   task_state_t *task = get_current_task_state();

   // restore registers
   if(task->routine == E_NONE)
      return;

   // restore regs
   *regs = task->routine_return_regs;
   // restore fpu state
   fpu_restore_routine(task);

   if(task->routine == E_CHECKCMD)
      cleanup_checkcmd_args(task->process, task->checkcmd_buffer);
   task->checkcmd_buffer = NULL;

   task->routine = E_NONE;

   // check for any other queued events and run if there are
   task_execute_queued_subroutine(regs, current_task);

   // queue notifications that were dropped while event queue was full
   if(task == task->process->threads[0])
      msg_retry_notifications(task->process);

   if(task->paused) {
      switch_task(regs, false); // yield
   }
}

void process_write_to_window(process_t *process, char *out, bool children) {
   // write to task main window if it exists, otherwise write to fd 1
   int w = process->window;
   if(w >= 0 && w < getWindowCount() && !getWindow(w)->closed) {
      gui_window_t *window = getWindow(w);
      window_writestr(out, window->txtcolour, w);
      if(children) {
         for(int i = 0; i < window->child_count; i++) {
            if(!window->children[i] || ((gui_window_t*)window->children[i])->closed)
               continue;
            window_writestr(out, window->txtcolour, get_window_index_from_pointer(window->children[i]));
         }
      }
   } else {
      // write to fd/handle 1 (stdout)
      kobj_handle_t fd1 = get_process_stdio(process, 1); // opens if not already
      kobj_ref_t *ref = fd1 >= 0 ? process_get_kobj_type(process, fd1, KOBJ_FILE) : NULL;
      if(!ref || !(ref->rights & KOBJ_RIGHT_WRITE)) {
         debug_printf("process_write_to_window: invalid fd 1 / no main window\n");
         return;
      }
      fs_file_t *file = ref->inst->data;
      if(file->type == FS_TYPE_FILE && !get_current_task_state()->in_syscall) {
         debug_printf("process_write_to_window: can't write to file from irq\n"); // write to file may block
         return;
      }
      int r = fs_write(file, (uint8_t*)out, strlen(out), -1);
      if(r > 0 && file->type == FS_TYPE_PIPE && file->pipe)
         fs_pipe_wake_reader(file->pipe);
   }
}

static void double_fault_handler() {
   window_writestr("Double fault exception, hanging kernel\n", COLOUR_RED, 0);
   debug_printf("eip: 0x%h / esp: 0x%h / task: %i", tss_start.eip, tss_start.esp, current_task);
   if(current_task >= 0 && current_task < TOTAL_TASKS) {
      task_state_t *task = &gettasks()[current_task];
      if(task->in_syscall)
         debug_printf(" / syscall: %i", task->syscall_no);
      debug_printf("\nTask kstack: 0x%h-0x%h\n", task->kernel_stack_top - KSTACK_SIZE + 0x1000, task->kernel_stack_top);
      if(tss_start.esp >= task->kernel_stack_top - KSTACK_SIZE && tss_start.esp <= task->kernel_stack_top - KSTACK_SIZE + 0x1000) {
         // inside stack guard
         window_writestr("kernel stack overflow\n", COLOUR_RED, 0);
      }
   }
   kernel_panic();
   while(true) {}
}

void tss_init() {
   // setup tss entry in gdt
   extern gdt_entry_t gdt_tss;
   extern tss_t tss_start;

   uint32_t base = (uint32_t)&tss_start;
   uint32_t limit = sizeof(tss_t) - 1;
   uint8_t gran = 0x00;

   gdt_tss.base_low = (base & 0xFFFF);
	gdt_tss.base_middle = (base >> 16) & 0xFF;
	gdt_tss.base_high = (base >> 24) & 0xFF;

   gdt_tss.limit_low = (limit & 0xFFFF);
	gdt_tss.granularity = ((limit >> 16) & 0x0F);
   gdt_tss.granularity |= (gran & 0xF0);
}

void tss_df_init() {
   // setup double fault tss (uses separate kstack)
   extern tss_t df_tss_start;
   uint32_t base = (uint32_t)&df_tss_start;
   uint32_t limit = sizeof(tss_t) - 1;
   uint8_t gran = 0x00;
   extern gdt_entry_t gdt_df_tss;
   
   gdt_df_tss.base_low = (base & 0xFFFF);
	gdt_df_tss.base_middle = (base >> 16) & 0xFF;
	gdt_df_tss.base_high = (base >> 24) & 0xFF;

   gdt_df_tss.limit_low = (limit & 0xFFFF);
	gdt_df_tss.granularity = ((limit >> 16) & 0x0F);
   gdt_df_tss.granularity |= (gran & 0xF0);

   df_tss_start.eip = (uint32_t)&double_fault_handler;
}

// launch/string args are constructed by the kernel in two places: api_launch_task, endtask_debug
void free_launch_args(char **args, int argc) {
   if(!args) return;
   for(int i = 0; i < argc; i++) {
      if(args[i])
         kfree(args[i]);
   }
   kfree(args);
}

process_t *current_servicing_process = NULL;

bool task_addr_demand_paged(process_t *process, uint32_t addr) {
   vm_region_t *region = process_find_vm(process, addr);
   return region && (region->type == VM_HEAP || region->type == VM_SBRK); // within heap
}

bool task_demand_map(process_t *process, uint32_t addr) {
   // allocate and map a zeroed page for a demand paged addr
   addr = addr & ~PAGE_MASK;  // page align
   int mapping = page_checkmapping(process->page_dir, addr);
   if(mapping == PAGE_USERRW) return true; // already mapped
   if(mapping != PAGE_NOTPRESENT) { // avoid overwriting mappings
      debug_printf("task_demand_map failed: 0x%h mapped type %i\n", addr, mapping);
      return false;
   }
   vm_region_t *region = process_find_vm(process, addr);
   bool from_reserve = region && region->type == VM_HEAP && region->reserved > 0;
   if(from_reserve)
      mem_unreserve(1);
   paddr_t page = page_alloc(PAGE_SIZE); // returns physical addr
   if(!page) {
      if(from_reserve) mem_reserve(1);
      debug_printf("demand paging: system ran out of physical memory\n");
      return false;
   }
   memset(kmem_virt(page), 0, PAGE_SIZE); // zero mem

   if(!map(process->page_dir, (uint32_t)page, addr, 1, 1, 0)) {
      debug_printf("demand paging: couldn't map 0x%h\n", addr);
      kfree(kmem_virt(page));
      if(from_reserve) mem_reserve(1);
      return false;
   }
   invlpg(addr);
   if(from_reserve)
      region->reserved--;
   return true;
}

static int task_prefault(process_t *process, void *mem, int size) {
   // map lazy allocated pages to avoid fauling mid operation
   uint32_t vaddr = (uint32_t)mem;
   page_dir_entry_t *page_dir = process->page_dir;

   uint32_t base = vaddr & ~PAGE_MASK;
   int pages = (size+(vaddr&PAGE_MASK)+(PAGE_SIZE-1))/PAGE_SIZE;
   for(int i = 0; i < pages; i++) {
      uint32_t page_addr = base + i*PAGE_SIZE;
      int mapping = page_checkmapping(page_dir, page_addr);
      if(mapping == PAGE_USERRW) continue;
      if(!task_addr_demand_paged(process, page_addr)
      || !task_demand_map(process, page_addr))
         return i == 0 ? 0 : (int)(page_addr - vaddr);
   }
   return size;
}

int task_validate_str(process_t *process, char *str, int maxlen) {
   // validate str provided by user before kernel uses/reads it
   // out: len on success, -1 on invalid
   if(maxlen < 0) return -1;
   if(maxlen == 0) return 0;
   uint32_t vaddr = (uint32_t)str;
   page_dir_entry_t *page_dir = process->page_dir;

   // check mapping
   uint32_t base = vaddr & ~PAGE_MASK;
   int maxpages = (maxlen+(vaddr&PAGE_MASK)+(PAGE_SIZE-1))/PAGE_SIZE;
   for(int i = 0; i < maxpages; i++) {
      uint32_t page_addr = base + i*PAGE_SIZE;
      if(page_checkmapping(page_dir, page_addr) < PAGE_USERREAD) {
         maxpages = i;
         break;
      }
   }
   // nothing mapped at addr
   if(maxpages == 0) return -1;

   int mappedsize = maxpages*PAGE_SIZE - (vaddr&PAGE_MASK);
   int limit = mappedsize < maxlen ? mappedsize : maxlen;
   int len = strnlen((char*)vaddr, limit);
   if(len == limit)
      return limit < maxlen ? -1 : -2; // -1 ran out of mapping, -2 mapped without NULL in maxlen
   return len;
}

bool task_validate_mem(process_t *process, void *mem, int len, bool rw) {
   // check size len is mapped to user at addr
   if(len < 0) return false;
   if(len == 0) return true;
   uint32_t vaddr = (uint32_t)mem;
   page_dir_entry_t *page_dir = process->page_dir;

   int check = rw ? PAGE_USERRW : PAGE_USERREAD;
   // check mapping
   uint32_t base = vaddr & ~PAGE_MASK;
   int maxpages = (len+(vaddr&PAGE_MASK)+(PAGE_SIZE-1))/PAGE_SIZE;
   for(int i = 0; i < maxpages; i++) {
      uint32_t page_addr = base + i*PAGE_SIZE;
      if(page_checkmapping(page_dir, page_addr) < check
      && !(rw && task_addr_demand_paged(process, page_addr))) { // for writes allow lazy mapped mem - reads aren't allowed to allocate memory
         return false;
      }
   }
   return true;
}

int task_validate_maxsize(process_t *process, void *mem, int max, bool rw) {
   // get maximum mapped size of user provided area up to max - allows for partial read/writes
   if(max < 0) return -1;
   if(max == 0) return 0;
   uint32_t vaddr = (uint32_t)mem;
   page_dir_entry_t *page_dir = process->page_dir;

   int check = rw ? PAGE_USERRW : PAGE_USERREAD;
   // check mapping
   uint32_t base = vaddr & ~PAGE_MASK;
   int maxpages = (max+(vaddr&PAGE_MASK)+(PAGE_SIZE-1))/PAGE_SIZE;
   for(int i = 0; i < maxpages; i++) {
      uint32_t page_addr = base + i*PAGE_SIZE;
      if(page_checkmapping(page_dir, page_addr) < check
      && !(rw && task_addr_demand_paged(process, page_addr))) { // for writes allow lazy mapped mem - reads aren't allowed to allocate memory
         maxpages = i;
         break;
      }
   }
   if(maxpages == 0) return 0;
   int maxsize = maxpages*PAGE_SIZE - (vaddr&PAGE_MASK);
   if(maxsize < max)
      max = maxsize;
   return max;
}

// copy up to size bytes to task - checks mapped size
int copy_to_process(process_t *process, void *dest, void *src, size_t size) {
   if(!process) { // kernel owned buffer
      memcpy(dest, src, size);
      return size;
   }
   
   int maxsize = task_validate_maxsize(process, dest, size, 1);
   if(maxsize < 0 || (size > 0 && maxsize == 0)) return -1; // invalid buffer/size
   maxsize = task_prefault(process, dest, maxsize);
   if(size > 0 && maxsize == 0) return -1; // out of memory

   process_t *prev = current_servicing_process;
   current_servicing_process = process;
   page_dir_entry_t *old_dir = page_get_current();
   page_dir_entry_t *task_dir = process->page_dir;
   bool swapped = task_dir != old_dir;
   if(swapped) swap_pagedir(task_dir);
   memcpy(dest, src, maxsize);
   if(swapped) swap_pagedir(old_dir);
   current_servicing_process = prev;
   return maxsize;
}

int copy_to_task(int task, void *dest, void *src, size_t size) {
   process_t *process = task < 0 ? NULL : gettasks()[task].process;
   return copy_to_process(process, dest, src, size);
}

// copy up to size bytes from task - checks mapped size
int copy_from_process(process_t *process, void *dest, void *src, size_t size) {
   if(!process) { // kernel owned buffer
      memcpy(dest, src, size);
      return size;
   }

   int maxsize = task_validate_maxsize(process, src, size, 0);
   if(maxsize < 0 || (size > 0 && maxsize == 0)) return -1; // invalid buffer/size

   process_t *prev = current_servicing_process;
   current_servicing_process = process;
   page_dir_entry_t *old_dir = page_get_current();
   page_dir_entry_t *task_dir = process->page_dir;
   bool swapped = task_dir != old_dir;
   if(swapped) swap_pagedir(task_dir);
   memcpy(dest, src, maxsize);
   if(swapped) swap_pagedir(old_dir);
   current_servicing_process = prev;
   return maxsize;
}

int copy_from_task(int task, void *dest, void *src, size_t size) {
   process_t *process = task < 0 ? NULL : gettasks()[task].process;
   return copy_from_process(process, dest, src, size);
}

kobj_ref_t *process_get_kobj(process_t *process, kobj_handle_t h) {
   if(!process || h < 0) return NULL;
   int index = KOBJ_HANDLE_INDEX(h);
   if(index >= PROCESS_MAX_KOBJ) return NULL;
   kobj_ref_t *ref = process->kobj[index];
   if(!ref || !ref->inst) return NULL;
   uint32_t check = (uint32_t)h >> 16;
   if(check != KOBJ_HANDLE_CHECK(ref->uid)) {
      debug_printf("process_get_kobj: stale handle 0x%h (process %u)\n", h, process->uid);
      return NULL;
   }
   return ref;
}

kobj_ref_t *process_get_kobj_type(process_t *process, kobj_handle_t h, kobj_type_t type) { // validates type
   kobj_ref_t *ref = process_get_kobj(process, h);
   if(!ref || ref->inst->obj->type != type) return NULL;
   return ref;
}

kobj_handle_t process_acquire_kobj(process_t *process, kobj_inst_t *kobj_inst, uint32_t rights) {
   // take first free slot
   kobj_handle_t h = 0;
   while(h < PROCESS_MAX_KOBJ && process->kobj[h])
      h++;
   if(h == PROCESS_MAX_KOBJ) {
      debug_printf("Process %u hit max kobj limit\n", process->uid);
      return -1;
   }
   kobj_ref_t *ref = create_kobj_ref(kobj_inst, rights);
   if(!ref) return -1;
   process->kobj[h] = ref;
   process->kobj_count++;
   return h | (KOBJ_HANDLE_CHECK(ref->uid) << 16); // includes checkbits
}

bool process_release_kobj(process_t *process, kobj_handle_t h) {
   kobj_ref_t *ref = process_get_kobj(process, h);
   if(!ref) return false;
   if(!kobj_release(ref, process, false)) return false;
   process->kobj[KOBJ_HANDLE_INDEX(h)] = NULL;
   process->kobj_count--;
   return true;
}

void process_release_kobjs(process_t *process) {
   // when ending process

   for(int pass = 0; pass < 2; pass++) {
      bool device_pass = pass == 0;
      for(int i = 0; i < PROCESS_MAX_KOBJ; i++) {
         kobj_ref_t *ref = process->kobj[i];
         if(!ref) continue;
         bool is_device = ref->inst->obj->stop_func != NULL;
         // release devices first in pass 0
         if(is_device != device_pass) continue;
         if(!kobj_release(ref, process, true)) continue;
         process->kobj[i] = NULL;
         process->kobj_count--;
      }
   }
}

bool kobj_ref_can_copy(kobj_ref_t *ref, bool same_process, uint32_t rights) {
   uint32_t needed = same_process ? KOBJ_RIGHT_DUPLICATE : KOBJ_RIGHT_TRANSFER;
   return (ref->rights & needed) && (ref->rights & rights);
}

// duplicate handle into receive_process's kobjs
kobj_handle_t process_copy_kobj(process_t *send_process, process_t *receive_process, kobj_handle_t handle, uint32_t rights) {
   kobj_ref_t *ref = process_get_kobj(send_process, handle);
   if(!ref || !kobj_ref_can_copy(ref, send_process == receive_process, rights))
      return -1;
   uint32_t new_rights = ref->rights & rights;
   kobj_inst_t *inst = ref->inst;
   kobj_handle_t h = process_acquire_kobj(receive_process, inst, new_rights); // new handle
   if(h < 0)
      return -2;
   kobj_ref_t *new_ref = process_get_kobj(receive_process, h);
   bool success = !inst->obj->connect_func || inst->obj->connect_func(new_ref, receive_process);
   if(!success) {
      process_release_kobj(receive_process, h);
      return -1;
   }
   return h;
}

bool process_copy_stdio(process_t *send_process, process_t *receive_process, kobj_handle_t handles[3]) {
   for(int i = 0; i < 3; i++) {
      if(handles[i] == STDIO_DEFAULT) continue; // lazy allocate
      kobj_handle_t h = handles[i] == STDIO_INHERIT ? i : handles[i];
      if(h < 0) return false;
      if(h < 3) h = get_process_stdio(send_process, h);
      if(h < 0) return false;
      h = process_copy_kobj(send_process, receive_process, h, KOBJ_RIGHT_SAME);
      if(h < 0) return false;
      receive_process->stdio[i] = h;
   }
   return true;
}

uint32_t process_map_kobj(process_t *process, kobj_ref_t *ref, int index) {
   if(!(ref->rights & KOBJ_RIGHT_READ))
      return 0; // READ required for map
   bool rw = ref->rights & KOBJ_RIGHT_WRITE;
   kobj_inst_t *inst = ref->inst;
   kobj_mapping_t mapping;
   if(!inst->obj->map_func || !inst->obj->map_func(inst, index, &mapping))
      return 0;
   uint32_t flags = (rw ? VM_FLAG_WRITE : 0)|(mapping.no_cache ? VM_FLAG_NO_CACHE : 0);
   uint32_t offset = mapping.paddr & PAGE_MASK;
   mapping.size = page_align_up(mapping.size + offset);
   vm_region_t *region = process_alloc_vm(process, VM_KOBJ, mapping.size, flags, inst);
   if(!region)
      return 0;
   if(!map_size(process->page_dir, mapping.paddr - offset, region->vaddr, mapping.size, 1, rw, mapping.no_cache)) {
      process_unmap_vm(process, region->vaddr);
      return 0;
   }
   process->vm_space.no_allocated += mapping.size/PAGE_SIZE;
   return region->vaddr + offset;
}

vm_region_t *process_alloc_vm(process_t *process, vm_region_type_t type, uint32_t size, uint32_t flags, kobj_inst_t *inst) {
   uint32_t range_start = vm_ranges[type].start;
   uint32_t range_end = vm_ranges[type].end;
   return vm_alloc(&process->vm_space, type, range_start, range_end, size, flags, inst);
}

vm_region_t *process_alloc_vm_at(process_t *process, vm_region_type_t type, uint32_t vaddr, uint32_t size, uint32_t flags, kobj_inst_t *inst) {
   return vm_alloc_at(&process->vm_space, type, vaddr, size, flags, inst);
}

// find which vm region addr is in
vm_region_t *process_find_vm(process_t *process, uint32_t vaddr) {
   return vm_find(&process->vm_space, vaddr);
}

bool process_unmap_vm(process_t *process, uint32_t vaddr) {
   return vm_unmap(&process->vm_space, vaddr);
}

// free all vm (ie on process end)
void process_free_vm(process_t *process) {
   vm_space_free(&process->vm_space);
}

uint32_t get_task_event_counter() {
   return task_event_counter;
}

kobj_handle_t get_process_stdio(process_t *process, int fd) {
   if(fd < 0 || fd > 2) return -1;
   kobj_handle_t h = process->stdio[fd];
   if(h < 0) {
      switch(fd) {
         case 0:
            h = fs_open(process, -1, "/dev/stdin", FS_RIGHTS_R, 0);
            break;
         case 1:
            h = fs_open(process, -1, "/dev/stdout", FS_RIGHTS_W, 0);
            break;
         case 2:
            h = fs_open(process, -1, "/dev/stderr", FS_RIGHTS_W, 0);
            break;
      }
   }
   process->stdio[fd] = h;
   return h;
}

// respects stdio aliases
kobj_handle_t process_resolve_handle(process_t *process, kobj_handle_t h) {
   if(h >= 0 && h <= 2)
      return get_process_stdio(process, h);
   return h;
}

void tasks_tick() {
   if(!switching) return;
   get_current_task_state()->ticks++;   
}

static kobj_inst_t *process_get_obj_inst(process_t *process) {
   if(!process->obj_inst) {
      // lazy allocate
      process_obj_t *obj = kmalloc(sizeof(process_obj_t));
      if(!obj) return NULL;
      obj->state = PROCESS_STATE_RUNNING;
      obj->process = process;
      obj->exit_code = 0;
      obj->process_uid = process->uid;
      obj->task_id = process->threads[0]->task_id; // main thread taskid
      kobj_inst_t *inst = create_kobj_inst(KOBJ_PROCESS, obj);
      if(!inst) {
         kfree(obj);
         return NULL;
      }
      kobj_add_ref(inst); // held by kernel
      process->obj_inst = inst;
   }
   return process->obj_inst;
}

// main thread changed (via deferred end_task)
static void process_set_main_thread(process_t *process) {
   if(!process->obj_inst) return;
   process_obj_t *obj = process->obj_inst->data;
   obj->task_id = process->threads[0]->task_id;
}

// called on process end (teardown)
static void process_detach_obj(process_t *process, int exit_code) {
   kobj_inst_t *inst = process->obj_inst;
   if(!inst) return;
   process_obj_t *obj = inst->data;
   obj->process = NULL;
   obj->exit_code = exit_code;
   obj->state = PROCESS_STATE_ENDED;
   process->obj_inst = NULL;
   kobj_release_ref(inst); // release kernel's ref
}

handle_t create_process_handle(process_t *owner, process_t *process) {
   kobj_inst_t *inst = process_get_obj_inst(process);
   return inst ? process_acquire_kobj(owner, inst, KOBJ_RIGHT_SAME) : -1;
}

void free_process_handle(kobj_inst_t *inst) {
   process_obj_t *process_obj = inst->data;
   kfree(process_obj);
}

process_t *process_from_uid(uint32_t uid) {
   for(int i = 0; i < TOTAL_TASKS; i++) {
      task_state_t *task = &tasks[i];
      if(task->enabled && task->process && task->process->uid == uid)
         return task->process;
   }
   return NULL;
}

// 0 = main thread
static task_state_t *process_find_thread(process_t *process, uint32_t uid) {
   if(uid == 0) return process->threads[0];
   for(int i = 0; i < MAX_TASK_THREADS; i++) {
      task_state_t *thread = process->threads[i];
      if(thread && thread->task_uid == uid) return thread;
   }
   return NULL;
}

bool process_control(kobj_ref_t *ref, process_t *process, int operation, uint32_t arg, uint32_t *out) {
   (void)out;
   (void)process;
   if(!(ref->rights & KOBJ_RIGHT_CONTROL)) return false;
   kobj_inst_t *inst = ref->inst;
   process_obj_t *process_obj = inst->data;
   if(!process_obj->process) return false;

   task_state_t *task = process_find_thread(process_obj->process, arg);
   if(!task) return false;

   switch(operation) {
      case PROCESS_CTRL_UNPAUSE:
         if(task->paused && task->pause_reason != PAUSE_LAUNCH && task->pause_reason != PAUSE_SNOOZE) {
            debug_printf("Couldn't unpause task %i - paused for reason %i\n", task->task_id, task->pause_reason);
            return false;
         }
         if(!task->paused) {
            task->wake_pending = true; // latch it for the next snooze
            return true;
         }
         task_resume(task);
         task_interrupt_set(task->task_id, true); // run it once the syscall finishes
         return true;
      case PROCESS_CTRL_KILL:
         return end_task(task->task_id, END_STATUS_KILLED_SYSCALL) != END_FAILED; // killed or kill deferred
   }

   return false;
}

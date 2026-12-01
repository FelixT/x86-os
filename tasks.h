#ifndef TASKS_H
#define TASKS_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "gui.h"
#include "fat.h"
#include "memory.h"
#include "interrupts.h"
#include "registers_t.h"
#include "elf.h"
#include "paging.h"
#include "fs.h"
#include "pci.h"
#include "kobj.h"
#include "kqueue.h"

#define TASK_STACK_SIZE 0x0004000

#define TOTAL_TASKS 32
#define MAX_TASK_THREADS 4

#define USR_CODE_SEG (8*3)
#define USR_DATA_SEG (8*4)
#define TSU_DF_SEG   (8*6)

typedef struct task_state_t task_state_t;

#define TASK_EVENT_MAX_ARGS 4

// all events that callback to task
typedef enum {
   E_NONE, // not in a routine
   E_DRAGGED,
   E_CLICK,
   E_RELEASE,
   E_RIGHTCLICK,
   E_KEYPRESS,
   E_KEYRELEASE,
   E_HOVER,
   E_SCROLL,
   E_RESIZE,
   E_CLOSE,
   E_CHECKCMD,
   E_MOUSEOUT,
   E_MSG,
   E_EVENT
} task_event_type_t;

typedef struct task_event_t {
   task_event_type_t type;
   uint32_t addr; // subroutine addr
   uint32_t args[TASK_EVENT_MAX_ARGS];
   int argc;
} task_event_t;

#define EVENT_QUEUE_SIZE 64

typedef enum {
   PAUSE_NONE = 0,
   PAUSE_SNOOZE, // api_snooze, woken by events (currently msg, unpause syscall, todo: any callback)
   PAUSE_LAUNCH, // launched paused, needs api_unpause
   PAUSE_READ, // read/write
   PAUSE_SLEEP, // wait on timer
   PAUSE_FUTEX, // wait on futex_wake
   PAUSE_ESCALATE, // wait on privilege dialog
   PAUSE_MSG_WRITE, // msg_wait_on_receive - wait on peer read
   PAUSE_CRASH, // frozen after a crash - nothing resumes
   PAUSE_MSG_CALL, // waiting after call e.g. client waiting for reply
   PAUSE_MSG_RECEIVE, // server waiting for call from client
   PAUSE_KSYNC, // waiting on mutex
   PAUSE_KTHREAD // waiting for event
} task_pause_reason_t;

#define PROCESS_MAX_KOBJ 64

#define VM_FLAG_WRITE 1
#define VM_FLAG_NO_CACHE 2

typedef enum {
   VM_KOBJ,
   VM_HEAP,
   VM_SBRK, // legacy heap
   VM_STACK, // mem reserved for user stack
   VM_PROG,
   VM_RESERVED // reserved for kernel
} vm_region_type_t;

typedef struct vm_region_range_t {
   uint32_t start;
   uint32_t end;
} vm_region_range_t;

typedef struct vm_region_t {
   uint32_t vaddr;
   vm_region_type_t type;
   kobj_inst_t *inst; // inst the mapping belongs to (VM_KOBJ)
   uint32_t size;
   uint32_t flags;
   int reserved; // pages counted in alloc_pages (mem_reserve) but not yet faulted in
   struct vm_region_t *next; // sorted by vaddr
} vm_region_t;

#define PROCESS_STATE_RUNNING 0
#define PROCESS_STATE_ENDED 1
// todo: #define PROCESS_STATE_CRASHED 2

typedef struct process_obj_t {
   process_t *process; // NULL if ended
   uint32_t process_uid;
   int task_id; // main thread taskid
   int exit_code; // main thread exit code
   int state;
} process_obj_t;

// process struct - shared between threads
typedef struct process_t {
   uint32_t uid;
   uint32_t prog_start; // physical addr of start of program
   uint32_t prog_entry; // addr of program entry point, may be different from prog_start
   uint32_t prog_size;
   bool privileged;
   int window; // the task's main window. additional windows are children of this
   uint32_t vmem_start; // virtual address where program is loaded
   uint32_t vmem_end;
   page_dir_entry_t *page_dir;
   char working_dir[256]; // current working directory
   char exe_path[256]; // location of executable
   kobj_inst_t *obj_inst; // lazy allocated instance to process_obj_t kobj inst, shared between all process handles

   // resources
   kobj_ref_t *kobj[PROCESS_MAX_KOBJ];
   int kobj_count; // live refs (handles are slot indices, reused)
   vm_region_t *regions;

   kobj_handle_t stdio[3]; // lazy allocated
   int no_allocated; // mapped pages (via process_map_kobj)
   uint32_t heap_start; // legacy - used for sbrk
   uint32_t heap_end; // 'break point'

   char **launch_args; // todo: store on stack
   int launch_argc;
   handle_t *launch_handles;
   int launch_handle_c;

   void (*msg_func)(handle_t conn_h, uint32_t flags);
   bool msg_notify_pending; // msg event callback was dropped, requeue when slot opens

   task_state_t *threads[MAX_TASK_THREADS];
   int no_threads;
} process_t;

typedef struct task_state_t {
   bool enabled;
   bool reserved; // claimed by get_free_task_index
   bool paused; // thread won't be scheduled
   task_pause_reason_t pause_reason;
   bool wake_pending;
   bool crashed;
   bool kill_pending;
   int pending_kill_status;
   int task_id;
   uint32_t task_uid;
   uint32_t stack_base; // phys address of stack allocation (mapped above the guard to v_stack_start+0x1000)
   uint32_t v_stack_start; // vaddr
   uint32_t kernel_stack_top; // phys address (identity mapped)
   uint32_t kernel_esp; // kernel stack pointer (0 if not parked in kernel)
   uint8_t *fpu_save; // lazily allocated 512 byte region for fxsave
   uint8_t *routine_return_fpu_save; // lazy allocated
   registers_t registers;
   registers_t routine_return_regs;
   void *checkcmd_buffer;
   task_event_type_t routine;
   bool in_syscall;
   uint16_t syscall_no;
   bool allow_irq; // while true, interrupts can run on this task stack

   uint32_t ticks;

   kqueue_t event_queue;
   task_event_t event_buf[EVENT_QUEUE_SIZE];

   // sync info
   struct kmutex_t *mutex; // mutex this task is waiting on
   struct task_state_t *mutex_next_waiter; // next task in the mutex's waiters queue
   struct kmutex_t *owned_mutexes; // linked list of mutexes held by this task

   process_t *process; // parent process
} task_state_t;

#define END_STATUS_SUCCESS 0
#define END_STATUS_KILLED -1 // killed by kernel
#define END_STATUS_KILLED_CRASHED -2 // killed following program crash (overrides others)
#define END_STATUS_KILLED_WINDOW -3 // killed by closing the window
#define END_STATUS_KILLED_SYSCALL -4 // killed by api_kill_task
#define END_STATUS_EXIT_INVALID -5 // invalid status provided to exit()
#define END_STATUS_CREATE_FAILED -6

typedef enum {
   END_FAILED,
   END_DONE,
   END_DEFERRED
} end_result_t;

int create_task_entry(int index, uint32_t entry, uint32_t size, bool privileged, process_t *process);
bool task_map_stack(task_state_t *task, int thread_no);
bool setup_task_init(int index);
bool setup_task_window(int index, bool focus, bool minimised);
void task_discard_entry(int index);
void free_launch_args(char **args, int argc);

end_result_t end_task(int index, registers_t *regs, int status);
void tasks_alloc();
void tasks_init();
void switch_task(registers_t *regs, bool resume);
bool switch_to_task(int index, registers_t *regs);
void switch_from_user(registers_t *regs, int index);
bool tasks_launch_binary(char *path);
int tasks_launch_elf(char *path, int argc, char **args, bool focus, bool minimised);
int process_spawn_elf(uint8_t *prog, int size, int argc, char **args, int handle_count, uint32_t flags, bool focus, bool minimised);
void task_abort_setup(int index);
void unshare_heap_page(page_dir_entry_t *dir, uint32_t addr);
uint32_t get_task_event_counter();

void pause_task(int index, registers_t *regs); // freeze task after crash
bool kernel_yield();
void kernel_block();
void kernel_yield_if_blocking();
bool kernel_yield_to(int next_index);
bool kernel_yield_parking();
bool kernel_yield_to_parking(int next_index);
bool launch_kthread(void *func, char *name, bool run);
bool is_kthread(task_state_t *task);
#define LAUNCH_KTHREAD(func, run) launch_kthread(func, #func, run)
void end_kthread(int task);

task_state_t *gettasks();

int get_current_task_window();
int get_task_window(int task);
int get_current_task();
task_state_t *get_current_task_state();
page_dir_entry_t *get_current_task_pagedir();
int get_task_from_window(int windowIndex);
int get_free_task_index();
void task_unreserve(int task);

bool task_call_subroutine(registers_t *regs, task_state_t *task, task_event_type_t type, uint32_t addr, uint32_t *args, int argc);
bool task_queue_subroutine(task_state_t *task, task_event_type_t type, uint32_t addr, uint32_t *args, int argc);
void task_subroutine_end(registers_t *regs);
bool task_execute_queued_subroutine(void *regs, int taskid); // returns whether a routine was launched
void task_wake(task_state_t *task); // latched wake - only resumes a snoozing thread
void task_pause(task_state_t *task, task_pause_reason_t reason);
void task_resume(task_state_t *task);
void tss_init();
void tss_df_init();

void task_write_to_window(int task, char *out, bool children);
void task_reset_windows(int task);

bool task_addr_demand_paged(process_t *process, uint32_t addr);
int task_validate_str(process_t *process, char *str, int maxlen);
bool task_validate_mem(process_t *process, void *mem, int len, bool rw);
int task_validate_maxsize(process_t *process, void *mem, int max, bool rw);
bool task_demand_map(process_t *process, uint32_t addr);

int copy_to_task(int task, void *dest, void *src, size_t size);
int copy_from_task(int task, void *dest, void *src, size_t size);

kobj_handle_t process_acquire_kobj(process_t *process, kobj_inst_t *kobj_inst, uint32_t rights);
kobj_ref_t *process_get_kobj(process_t *process, kobj_handle_t h);
kobj_ref_t *process_get_kobj_type(process_t *process, kobj_handle_t h, kobj_type_t type);
bool process_release_kobj(process_t *process, kobj_handle_t h);
void process_release_kobjs(process_t *process);
bool kobj_ref_can_copy(kobj_ref_t *ref, bool same_process, uint32_t rights);
kobj_handle_t process_copy_kobj(process_t *send_process, process_t *receive_process, kobj_handle_t handle, uint32_t rights);
bool process_copy_stdio(process_t *send_process, process_t *receive_process, kobj_handle_t handles[3]);
kobj_handle_t get_process_stdio(process_t *process, int fd);
kobj_handle_t process_resolve_handle(process_t *process, kobj_handle_t h);

vm_region_t *process_alloc_vm(process_t *process, vm_region_type_t type, uint32_t size, uint32_t flags, kobj_inst_t *inst);
vm_region_t *process_alloc_vm_at(process_t *process, vm_region_type_t type, uint32_t vaddr, uint32_t size, uint32_t flags, kobj_inst_t *inst);
bool process_unmap_vm(process_t *process, uint32_t vaddr);
void process_free_vm(process_t *process);
vm_region_t *process_find_vm(process_t *process, uint32_t vaddr);
uint32_t process_map_kobj(process_t *process, kobj_ref_t *ref, int index);

void tasks_tick();
handle_t create_process_handle(process_t *owner, process_t *process);
void free_process_handle(kobj_inst_t *inst);
bool check_process_handle_access(process_t *process, process_t *target, handle_t h);

void task_interrupt_save();
void task_interrupt_complete(registers_t *regs);
bool task_interrupt_set(int taskid, bool replace);

#endif

#ifndef API_TASKS_H
#define API_TASKS_H

#include "stdint.h"
#include "stdbool.h"

#include "fs.h"
#include "kobj.h"

typedef struct api_task_t {
   int id;
   uint32_t uid;
   bool enabled;
   bool paused;
   uint32_t ticks;
   int parentid;
   uint32_t process_uid;
   bool cur_process; // task is thread of calling process
   // per process - populated for main thread only
   uint32_t heap_start; // heap/end of ds (vmem location)
   uint32_t heap_end;
   uint32_t prog_entry; // addr of program entry point
   uint32_t prog_size;
   uint32_t vmem_start; // virtual address where program is loaded
   uint32_t vmem_end;
   int no_allocated;
   bool privileged;
   char working_dir[MAX_PATH];
   char exe_path[MAX_PATH];
   char main_window_name[32];
} api_task_t;

#define STDIO_INHERIT -2 // copy from parent
#define STDIO_DEFAULT -3 // default (lazy open new stdio handles)
#define STDIO_ALL_INHERIT {STDIO_INHERIT, STDIO_INHERIT, STDIO_INHERIT} // copy all
#define STDIO_ALL_DEFAULT {STDIO_DEFAULT, STDIO_DEFAULT, STDIO_DEFAULT}

#define LAUNCH_PAUSED (1u << 1) // start paused
#define LAUNCH_HANDLE (1u << 2) // return handle
#define LAUNCH_NO_WINDOW (1u << 3)
#define LAUNCH_INHERIT_CWD (1u << 4) // copy working directory from parent

#define API_LAUNCH_MAX_ARGS 32
#define API_LAUNCH_MAX_HANDLES 32

typedef struct api_launch_info_t {
   handle_t h; // file handle to read the program from
   int argc;
   char **args;
   uint32_t flags;
   handle_t stdio_handles[3];
   msg_handle_t *launch_handles;
   int handle_count;
   msg_handle_t root;
} api_launch_info_t;

typedef enum { // arg: thread task uid or 0 for main thread
   PROCESS_CTRL_UNPAUSE,
   PROCESS_CTRL_KILL
} process_ctrl_t;

#endif
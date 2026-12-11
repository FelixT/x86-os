#include "api.h"

#include "tasks.h"
#include "window.h"
#include "fat.h"
#include "api.h"
#include "bmp.h"
#include "events.h"
#include "font.h"
#include "windowmgr.h"
#include "window_popup.h"
#include "fs.h"
#include "time.h"
#include "futex.h"
#include "shared.h"
#include "pci.h"
#include "msg.h"
#include "dma.h"
#include "timer.h"

static void (*const api_handlers[API_RESERVED_END])(registers_t*) = {
   [API_WRITE_STRING] = &api_write_string,
   [API_GET_TASK_EVENT_COUNT] = &api_get_task_event_count,
   [API_YIELD] = &api_yield,
   [API_CONTROL_HANDLE] = &api_control_handle,
   [API_HANDLE_INFO] = &api_handle_info,
   [API_TIMER_CREATE] = &api_timer_create,
   [API_RETURN_FRAMEBUFFER] = &api_return_framebuffer,
   [API_VM_ALLOC] = &api_vm_alloc,
   [API_REDRAW_WINDOW] = &api_redraw_window,
   [API_END_TASK] = &api_end_task,
   [API_WM_OVERRIDE] = &api_wm_override,
   [API_END_SUBROUTINE] = &api_end_subroutine,
   [API_GET_DATE] = &api_get_date,
   [API_RETURN_WINDOW_WIDTH] = &api_return_window_width,
   [API_RETURN_WINDOW_HEIGHT] = &api_return_window_height,
   [API_SET_WINDOW_SETTING] = &api_set_window_setting,
   [API_GET_WINDOW_SETTING] = &api_get_window_setting,
   [API_SET_WINDOW_POSITION] = &api_set_window_position,
   [API_DRAW_BMP] = &api_draw_bmp,
   [API_WRITE_STRING_AT] = &api_write_string_at,
   [API_CLEAR_WINDOW] = &api_clear_window,
   [API_SET_WINDOW_MINIMISED] = &api_set_window_minimised,
   [API_READ_DIR] = &api_read_dir,
   [API_GET_WINDOW_POSITION] = &api_get_window_position,
   [API_QUEUE_EVENT] = &api_queue_event,
   [API_SLEEP] = &api_sleep,
   [API_LAUNCH_TASK] = &api_launch_task,
   [API_GET_SETTING] = &api_get_setting,
   [API_SET_SETTING] = &api_set_setting,
   [API_REDRAW_REGION] = &api_redraw_region,
   [API_NEW_FILE] = &api_new_file,
   [API_SET_WINDOW_TITLE] = &api_set_window_title,
   [API_SET_WORKING_DIR] = &api_set_working_dir,
   [API_GET_WORKING_DIR] = &api_get_working_dir,
   [API_READ] = &api_read,
   [API_SEEK] = &api_seek,
   [API_DEBUG_WRITE_STR] = &api_debug_write_str,
   [API_MKDIR] = &api_mkdir,
   [API_SBRK] = &api_sbrk,
   [API_OPEN] = &api_open,
   [API_WRITE] = &api_write,
   [API_CREATE_SCROLLBAR] = &api_create_scrollbar,
   [API_SET_SCROLLABLE_HEIGHT] = &api_set_scrollable_height,
   [API_SCROLL_TO] = &api_scroll_to,
   [API_GET_TIMER_TICK] = &api_get_timer_tick,
   [API_RENAME] = &api_rename,
   [API_FSIZE] = &api_fsize,
   [API_SET_WINDOW_SIZE] = &api_set_window_size,
   [API_GET_FONT_INFO] = &api_get_font_info,
   [API_CREATE_WINDOW] = &api_create_window,
   [API_CLOSE_WINDOW] = &api_close_window,
   [API_UNMAP] = &api_unmap,
   [API_CREATE_THREAD] = &api_create_thread,
   [API_GET_TASKS] = &api_get_tasks,
   [API_KILL_TASK] = &api_kill_task,
   [API_UNLINK] = &api_unlink,
   [API_RMDIR] = &api_rmdir,
   [API_PIPE] = &api_pipe,
   [API_UNPAUSE] = &api_unpause,
   [API_CLOSE] = &api_close,
   [API_DUP_HANDLE] = &api_dup_handle,
   [API_GET_TIME] = &api_get_time,
   [API_FUTEX_WAIT] = &api_futex_wait,
   [API_FUTEX_WAKE] = &api_futex_wake,
   [API_SHARED_CREATE] = &api_shared_create,
   [API_FOCUS_TASK] = &api_focus_task,
   [API_MAP] = &api_map,
   [API_GET_TASKID] = &api_get_taskid,
   [API_PCI_CONNECT] = &api_pci_connect,
   [API_PCI_EXISTS] = &api_pci_exists,
   [API_DMA] = &api_dma,
   [API_CLOSE_HANDLE] = &api_close_handle,
   [API_ESCALATE] = &api_escalate,
   [API_FPSIZE] = &api_fpsize,
   [API_TRUNCATE] = &api_truncate,
   [API_CREATE_PORT] = &api_create_port,
   [API_PORT_CONNECT] = &api_port_connect,
   [API_OVERRIDE_MSG] = &api_override_msg,
   [API_MSG_SEND] = &api_msg_send,
   [API_MSG_READ] = &api_msg_read,
   [API_WAIT_ON_RECEIVE] = &api_wait_on_receive,
   [API_SNOOZE] = &api_snooze,
   [API_MSG_CALL] = &api_msg_call,
   [API_MSG_RECEIVE] = &api_msg_receive,
   [API_MSG_REPLY] = &api_msg_reply,
};

// route syscall to handler
void api_route(uint32_t call, registers_t *regs) {
   if(call == 0 || call >= API_RESERVED_END || !api_handlers[call]) {
      debug_printf("Unknown syscall %i\n", call);
      return;
   }
   api_handlers[call](regs);
}

// helper funcs

static inline gui_window_t *api_get_window() {
   if(get_current_task_window() < 0) return NULL;
   gui_window_t *window = &gui_get_windows()[get_current_task_window()];
   if(window->closed) return NULL;
   return window;
}

static inline void api_write_to_task(char *out) {
   task_write_to_window(get_current_task(), out, false);
}

void api_printf(char *format, ...) {
   char buffer[512];
   va_list args;
   va_start(args, format);
   vsnprintf(buffer, 512, format, args);
   va_end(args);
   api_write_to_task(buffer);
}

gui_window_t *api_get_cwindow(int cindex) {
   gui_window_t *mainwindow = api_get_window();
   if(!mainwindow)
      return NULL;
   if(cindex == -1)
      return mainwindow;
   // get child window
   if(cindex < 0 || cindex >= mainwindow->child_count)
      return NULL;

   return mainwindow->children[cindex]; // note: guaranteed not to be closed
}

static inline int api_validate_str(char *str, int maxlen) {
   return task_validate_str(get_current_task_state()->process, str, maxlen);
}

static inline bool api_validate_mem(void *mem, int len, bool rw) {
   return task_validate_mem(get_current_task_state()->process, mem, len, rw);
}

static inline int api_validate_maxsize(void *mem, int max, bool rw) {
   return task_validate_maxsize(get_current_task_state()->process, mem, max, rw);
}

// write to correct registers even after potential task switch
static inline registers_t *api_write_regs(registers_t *regs, task_state_t *task) {
   return get_current_task_state() == task ? regs : &task->registers;
}

// write to correct registers after potential task switch or entering routine
static inline registers_t *api_return_regs(registers_t *regs, task_state_t *task, bool was_in_routine) {
   if(!was_in_routine && task->routine != E_NONE && get_current_task_state() == task)
      return &task->routine_return_regs;
   return api_write_regs(regs, task);
}

// api funcs

#define API_WRITESTR_MAX_LENGTH 0x2000

void api_write_string(registers_t *regs) {
   task_state_t *task = get_current_task_state();
   // write ebx
   // IN ebx str
   // IN ecx window/-1
   char *out;
   if(task->process->vmem_start == 0) // not elf
      out = (char*)(task->process->prog_entry + regs->ebx);
   else // elf
      out = (char*)regs->ebx;
   
   int len = api_validate_str(out, API_WRITESTR_MAX_LENGTH);
   if(len == -1) return; // invalid buffer
   bool truncate = false;
   // truncate long writes
   if(len == -2) {
      truncate = true;
      char *newout = kmalloc(API_WRITESTR_MAX_LENGTH+1);
      if(!newout) return;
      memcpy(newout, out, API_WRITESTR_MAX_LENGTH);
      newout[API_WRITESTR_MAX_LENGTH] = '\0';
      out = newout;
   }
   // write to task's main window
   if((int)regs->ecx == -1) {
      api_write_to_task(out);
      if(truncate)
         kfree(out);
      return;
   }
   // write to specified window
   gui_window_t *window = api_get_cwindow(regs->ecx);
   if(!window) {
      debug_printf("api_write_string: invalid window index %i\n", regs->ecx);
      api_write_to_task(out);
      if(truncate)
         kfree(out);
      return;
   }
   int windowindex = get_window_index_from_pointer(window);
   window_writestr(out, window->txtcolour, windowindex);
   if(truncate)
      kfree(out);
}

void api_write_string_at(registers_t *regs) {
   // IN: ebx = string address
   // IN: ecx = x
   // IN: edx = y
   // IN: esi = colour (-1 for window colour)
   // IN: edi = cindex (-1 for main window)
   char *str = (char*)regs->ebx;
   if(api_validate_str(str, 256) < 0) return;
   gui_window_t *window = api_get_cwindow(regs->edi);
   if(!window) return;
   int colour = regs->esi;
   if(colour == -1)
      colour = window->txtcolour;
   int windowindex = get_window_index_from_pointer(window);
   window_writestrat(str, colour, regs->ecx, regs->edx, windowindex);
}

void api_yield(registers_t *regs) {
   task_state_t *task = get_current_task_state();
   if(!task_execute_queued_subroutine(regs, task->task_id)) { // launch queued routine if any
      task_interrupt_set(-1, true); // yield once the syscall finishes
   }
}

void api_return_framebuffer(registers_t *regs) {
   // IN: ebx = window index or -2 for screen surface
   // OUT: ebx = framebuffer address (NULL for screen surface)
   // OUT: ecx = width
   // OUT: edx = height
   // NULL ebx on fail
   if(regs->ebx == (uint32_t)-2) {
      // screen surface
      regs->ebx = 0;
      regs->ecx = gui_get_width();
      regs->edx = gui_get_height();
      return;
   }

   gui_window_t *window = api_get_cwindow(regs->ebx);
   if(!window) {
      regs->ebx = (uint32_t)NULL;
      return;
   }
   uint32_t framebuffer = (uint32_t)window->framebuffer;
   uint32_t size = window->framebuffer_size;
   // map to task
   for(uint32_t i = framebuffer/0x1000; i < (framebuffer+size+0xFFF)/0x1000; i++) {
      map(get_current_task_pagedir(), i*0x1000, i*0x1000, 1, 1, 0);
   }
   regs->ebx = framebuffer;
   regs->ecx = window->surface.width;
   regs->edx = window->surface.height;
}

void api_return_window_width(registers_t *regs) {
   // IN: ebx = window index
   // OUT: ebx = framebuffer width
   gui_window_t *window = api_get_cwindow(regs->ebx);
   if(!window) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = window->width - (window->scrollbar && window->scrollbar->visible ? 14 : 0);
}

void api_return_window_height(registers_t *regs) {
   // IN: ebx = window index
   // OUT: ebx = framebuffer height
   gui_window_t *window = api_get_cwindow(regs->ebx);
   if(!window) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = window->height - TITLEBAR_HEIGHT;
}

void api_redraw_window(registers_t *regs) {
   // IN: ebx = window index
   gui_window_t *window = api_get_cwindow(regs->ebx);
   if(!window) return;
   window->needs_redraw = true;
   gui_draw_window(get_window_index_from_pointer(window));
}

void api_redraw_region(registers_t *regs) {
   // IN: ebx = x
   // IN: ecx = y
   // IN: edx = width
   // IN: esi = height
   // IN: edi = window

   gui_window_t *window = api_get_cwindow(regs->edi);
   if(!window) return;

   window_draw_content_region(window, regs->ebx, regs->ecx, regs->edx, regs->esi, true);
}

void api_end_task(registers_t *regs) {
   // return with status ebx
   int status = regs->ebx;
   api_printf("Ending with status %i\n", status);
   if(status < 0)
      status = END_STATUS_EXIT_INVALID; // negative codes reserved for kernel

   end_task(get_current_task(), regs, status);
}

void api_wm_override(registers_t *regs) {
   // IN: ebx - wm_action_t action
   // IN: ecx - callback function address
   // IN: edx - window cindex
   // OUT: ebx - bool success
   gui_window_t *window = api_get_cwindow(regs->edx);
   if(!window) {
      regs->ebx = 0;
      return;
   }
   void *func = (void*)regs->ecx;
   wm_action_t action = regs->ebx;
   switch(action) {
      case WM_KEYPRESS:
         window->keypress_func = func;
         break;
      case WM_KEYRELEASE:
         window->keyrelease_func = func;
         break;
      case WM_CHECKCMD:
         window->checkcmd_func = func;
         break;
      case WM_CLICK:
         window->click_func = func;
         break;
      case WM_MOUSERELEASE:
         window->release_func = func;
         break;
      case WM_DRAW:
         if(func != NULL) { // only used to remove default terminal draw func
            regs->ebx = 0;
            return;
         }
         window->draw_func = func;
         break;
      case WM_RESIZE:
         window->resize_func = func;
         break;
      case WM_DRAG:
         window->drag_func = func;
         break;
      case WM_HOVER:
         window->hover_func = func;
         break;
      case WM_CLOSE:
         if((int)regs->edx < 0) { // can't override main window
            regs->ebx = 0;
            return;
         }
         window->close_func = func;
         break;
      case WM_RIGHTCLICK:
         window->rightclick_func = func;
         break;
      case WM_MOUSEOUT:
         window->mouseout_func = func;
         break;
      default:
         regs->ebx = 0;
         return;
   }
   regs->ebx = 1;
}

void api_end_subroutine(registers_t *regs) {
   task_subroutine_end(regs) ;
}

void api_draw_bmp(registers_t *regs) {
   // IN: ebx = bmp address
   // IN: ecx = x
   // IN: edx = y
   // IN: esi = scale
   // IN: edi = white is transparent
   if(get_current_task_window() < 0) return;
   gui_window_t *window = &gui_get_windows()[get_current_task_window()];
   if(!api_validate_mem((void*)regs->ebx, sizeof(bmp_header_t)+sizeof(bmp_info_t), false))
      return;
   int size = bmp_filesize((uint8_t*)regs->ebx);
   if(size <= 0) return;
   if(!api_validate_mem((void*)regs->ebx, size, false))
      return;

   bmp_draw((uint8_t*)regs->ebx, &window->surface, regs->ecx, regs->edx, regs->edi, regs->esi);
}

void api_clear_window(registers_t *regs) {
   // IN: ebx = window cindex
   gui_window_t *window = api_get_cwindow(regs->ebx);
   if(!window) return;
   window_clearbuffer(window, window->bgcolour);
   window->text_index = 0;
   window->text_x = getFont()->padding;
   window->text_y = getFont()->padding;
}

void api_queue_event(registers_t *regs) {
   // IN: ebx = callback function
   // IN: ecx = how long to wait
   // IN: edx = msg
   uint32_t callback = regs->ebx;
   uint32_t delta = regs->ecx;

   events_add(delta, (void *)callback, (void*)regs->edx, get_current_task());
}

#define API_LAUNCH_MAX_ARGS 32
#define API_LAUNCH_MAX_HANDLES 32
void api_launch_task(registers_t *regs) {
   // IN: ebx = api_launch_info_t launch info
   // OUT: ebx = pid (-1 for failure)
   // OUT: ecx - handle
   api_launch_info_t *user_info = (api_launch_info_t*)regs->ebx;
   regs->ebx = -1;
   regs->ecx = -1;

   if(!api_validate_mem(user_info, sizeof(api_launch_info_t), false)) {
      debug_printf("api_launch_task: invalid info\n");
      return;
   }

   api_launch_info_t info_copy; // copy: task_setup_elf may yield
   memcpy(&info_copy, user_info, sizeof(api_launch_info_t));
   api_launch_info_t *info = &info_copy;

   if(info->handle_count < 0 || info->handle_count > API_LAUNCH_MAX_HANDLES) {
      debug_printf("api_launch_task: max %u handles\n", API_LAUNCH_MAX_HANDLES);
      return;
   }

   int handles_sz = sizeof(msg_handle_t) * info->handle_count;
   if(!api_validate_mem(info->launch_handles, handles_sz, false)) {
      debug_printf("api_launch_task: invalid handles\n");
      return;
   }

   if(info->argc < 0 || info->argc > API_LAUNCH_MAX_ARGS) {
      debug_printf("api_launch_task: max %u args\n", API_LAUNCH_MAX_ARGS);
      return;
   }

   task_state_t *parenttask = get_current_task_state();

   // copy args
   char **copied_args = NULL;
   if(info->args != NULL) {
      if(!api_validate_mem(info->args, info->argc*sizeof(char*), false)) {
         debug_printf("api_launch_task: invalid args\n");
         return;
      }

      copied_args = page_alloc(sizeof(char*) * (info->argc+1)); // args includes training null str
      if(!copied_args) return;
      memset(copied_args, 0, sizeof(char*) * (info->argc+1));
      for(int i = 0; i < info->argc; i++) {
         if(info->args[i] != NULL) {
            int len = api_validate_str(info->args[i], 0x1000);
            if(len < 0) {
               debug_printf("api_launch_task: arg %u is invalid\n", i);
               free_launch_args(copied_args, info->argc);
               return;
            }
            copied_args[i] = page_alloc(len + 1);
            if(!copied_args[i]) {
               free_launch_args(copied_args, info->argc);
               return;
            }
            strcpy(copied_args[i], info->args[i]);
         } else {
            copied_args[i] = NULL;
         }
      }
      copied_args[info->argc] = NULL;
   }

   // copy handles
   msg_handle_t *copied_handles = handles_sz > 0 ? kmalloc(handles_sz) : NULL;
   if(copied_handles)
      memcpy(copied_handles, info->launch_handles, handles_sz);
   else if(handles_sz > 0) {
      free_launch_args(copied_args, info->argc); // kmalloc failed
      return;
   }

   // read file handle
   int elf_size;
   char elf_path[FS_MAX_FILENAME];
   uint8_t *elf_content = fs_read_handle_kernel(parenttask->process, info->h, &elf_size, elf_path);
   if(!elf_content) {
      debug_printf("api_launch_task: failed to read handle\n");
      free_launch_args(copied_args, info->argc);
      if(copied_handles)
         kfree(copied_handles);
      return;
   }

   // set up the new task without switching context
   int new_task = process_spawn_elf(elf_content, elf_size, info->argc, copied_args, info->handle_count, info->flags, true, false);
   kfree(elf_content);
   if(new_task < 0) {
      debug_printf("api_launch_task failed\n");
      free_launch_args(copied_args, info->argc);
      if(copied_handles)
         kfree(copied_handles);
      return;
   }

   // created
   task_state_t *task = &gettasks()[new_task];

   // copy path
   strcpy(task->process->exe_path, elf_path);

   // copy stdio
   if(!process_copy_stdio(parenttask->process, task->process, info->stdio_handles)) {
      debug_printf("api_launch_task: failed to copy stdio handles\n");
      task_abort_setup(new_task);
      if(copied_handles)
         kfree(copied_handles);
      return;
   }

   // copy handles
   for(int i = 0; i < info->handle_count; i++) {
      // raw handles, matching msgs
      handle_t h = process_copy_kobj(parenttask->process, task->process, copied_handles[i].handle, copied_handles[i].rights);
      if(h < 0) {
         debug_printf("api_launch_task: failed to copy handle %u (%i)\n", h, i);
         task_abort_setup(new_task);
         kfree(copied_handles);
         return;
      }
      task->process->launch_handles[i] = h;
   }

   if(info->flags & LAUNCH_INHERIT_CWD)
      strcpy(task->process->working_dir, parenttask->process->working_dir);

   if(info->flags & LAUNCH_HANDLE) {
      // create handle
      handle_t h = create_process_handle(parenttask->process, task->process);
      if(h < 0) {
         debug_printf("api_launch_task: create handle failed\n");
         task_abort_setup(new_task);
         if(copied_handles)
            kfree(copied_handles);
         return;
      }
      regs->ecx = h;
   }

   // launched successfully - close handles with move flag
   for(int i = 0; i < info->handle_count; i++) {
      if(copied_handles[i].flags & MSG_HANDLE_MOVE)
         process_release_kobj(parenttask->process, copied_handles[i].handle);
   }

   regs->ebx = new_task;

   task->enabled = true;
   if(info->flags & LAUNCH_PAUSED)
      task_pause(task, PAUSE_LAUNCH);

   if(copied_handles)
      kfree(copied_handles);
}

void api_set_window_title(registers_t *regs) {
   // IN: ebx = title
   // IN: ecx = window child index
   int cindex = regs->ecx;
   process_t *process = get_current_task_state()->process;
   char *title = (char*)(regs->ebx + (process->vmem_start ? 0 : process->prog_entry)); // binary prog compatability
   if(api_validate_str(title, 20) < 0) return;

   gui_window_t *window = api_get_cwindow(cindex);
   if(!window) return;
   strcpy(window->title, title);
   window_draw_outline(window, true);
   toolbar_draw();
   if(window->active)
      menubar_draw();
}

void api_set_working_dir(registers_t *regs) {
   // IN: ebx = path
   char *path = (char*)regs->ebx;
   if(api_validate_str(path, 256) < 0)
      return;
   strcpy(gettasks()[get_current_task()].process->working_dir, path);
}

void api_get_working_dir(registers_t *regs) {
   // IN: ebx = size 256 buf for working dif
   // OUT: ebx = success
   char *buf = (char*)regs->ebx;
   if(!api_validate_mem(buf, 256, true)) {
      regs->ebx = 0;
      return;
   }
   strcpy((char*)regs->ebx, gettasks()[get_current_task()].process->working_dir);
   regs->ebx = 1;
}

void api_debug_write_str(registers_t *regs) {
   if(!api_validate_str((char*)regs->ebx, API_WRITESTR_MAX_LENGTH))
      return;
   debug_printf("t%iw%i: %s\n", get_current_task(), get_current_task_window(), regs->ebx);
}

void api_vm_alloc(registers_t *regs) {
   // IN: ebx - int size
   // IN: ecx - bool reserve physical memory
   // OUT: ebx - addr or NULL
   int size = regs->ebx;
   bool reserve = regs->ecx;
   regs->ebx = 0;
   if(size <= 0) return;
   int pages = (size + PAGE_SIZE-1)/PAGE_SIZE;
   if(reserve && !mem_reserve(pages)) return;
   process_t *process = get_current_task_state()->process;
   vm_region_t *region = process_alloc_vm(process, VM_HEAP, size, VM_FLAG_WRITE, NULL);
   if(!region) {
      if(reserve) mem_unreserve(pages);
      return;
   }
   if(reserve)
      region->reserved += pages;
   regs->ebx = region->vaddr;
}

void api_sbrk(registers_t *regs) {
   // change heap size
   // legacy - use vm_alloc

   // IN: ebx - int increment/delta
   // OUT: ebx - old heap end, -1 on error
   int delta = (int)regs->ebx;
   task_state_t *task = &gettasks()[get_current_task()];

   uint32_t old_heap_end = (uint32_t)task->process->heap_end; // saved for return
   int old_heapsize = (int)(task->process->heap_end - task->process->heap_start);
   int new_heapsize = old_heapsize + delta;

   regs->ebx = (uint32_t)-1;

   if(new_heapsize < 0) return;

   uint32_t old_end = page_align_up(task->process->heap_start + old_heapsize);
   uint32_t new_end = page_align_up(task->process->heap_start + new_heapsize);

   if(new_end >= VM_START) return; // sbrk vmem runs from end of prog vmem (heap_start) to VM_START

   uint32_t new_size = new_end - task->process->heap_start;

   if(new_end < old_end) {
      // shrink
      int delta_pages = (old_end - new_end) / 0x1000;
      for(int i = 0; i < delta_pages; i++) {
         uint32_t virt = old_end - (i + 1) * 0x1000;
         uint32_t phys = page_getphysical(task->process->page_dir, virt);
         unmap(task->process->page_dir, virt);
         if(phys != (uint32_t)-1)
            kfree((void*)phys);
      }
      vm_region_t *region = process_find_vm(task->process, task->process->heap_start);
      if(region) {
         if(new_size > 0)
            region->size = new_end - task->process->heap_start;
         else
            process_unmap_vm(task->process, task->process->heap_start);
      } else {
         debug_printf("api_sbrk: couldn't find region\n");
      }
   } else if(new_end > old_end) {
      vm_region_t *region = process_find_vm(task->process, task->process->heap_start);
      if(!region) {
         region = process_alloc_vm_at(task->process, VM_SBRK, task->process->heap_start, new_size, VM_FLAG_WRITE, NULL);
         if(!region) return;
      } else {
         if(region->type != VM_SBRK) return;
         // resize existing region
         if(region->next && region->next->vaddr < new_end) return; // can't resize - overlaps next region
         region->size = new_size;
      }
   }

   task->process->heap_end = task->process->heap_start + new_heapsize;
   regs->ebx = old_heap_end;
}

static kobj_inst_t *api_get_file_inst(kobj_handle_t h, uint32_t any_of, kobj_handle_t *out) {
   process_t *process = get_current_task_state()->process;
   h = process_resolve_handle(process, h);
   if(h < 0) return NULL;
   kobj_ref_t *ref = process_get_kobj_type(process, h, KOBJ_FILE);
   if(!ref) return NULL;
   // check ref rights match any of provided
   if(any_of && !(ref->rights & any_of)) {
      debug_printf("handle %u lacks rights 0x%h", h, any_of);
      return NULL;
   }
   if(out)
      *out = h;
   return ref->inst;
}

void api_open(registers_t *regs) {
   // IN: ebx - char* path
   // IN: ecx - flags (see fs.h)
   // OUT: ebx - int fd
   char *path = (char*)regs->ebx;
   int flags = (int)regs->ecx;
   if(api_validate_str(path, 256) < 0) {
      debug_printf("api_open: couldn't parse filename\n");
      regs->ebx = -1;
      return;
   }

   process_t *process = get_current_task_state()->process;

   kobj_handle_t file = fs_open(process, path, flags);
   if(file < 0) {
      if(flags & FS_FLAG_CREATE)
         debug_printf("api_open: could not create new file '%s'\n", path);
      regs->ebx = -1;
      return;
   }
   regs->ebx = file;
}

void api_truncate(registers_t *regs) {
   // IN: ebx - int fd
   // IN: ecx - size
   int handle = regs->ebx;
   int size = regs->ecx;

   regs->ebx = -1;

   kobj_inst_t *inst = api_get_file_inst(handle, KOBJ_RIGHT_WRITE, NULL);
   fs_file_t *file = inst ? inst->data : NULL;
   if(!file || !file->active) {
      debug_printf("api_truncate: fd inactive\n");
      return;
   }

   if(file->type != FS_TYPE_FILE) {
      debug_printf("api_truncate: invalid fd type\n");
      return;
   }

   kobj_add_ref(inst); // truncate may yield
   regs->ebx = fs_truncate(file, size);
   kobj_release_ref(inst);
}

void api_read(registers_t *regs) {
   // IN: ebx - int handle (fd)
   // IN: ecx - char *buf
   // IN: size_t count
   // OUT: size_t bytes read
   task_state_t *task = get_current_task_state();
   int handle = regs->ebx;
   char *buf = (char*)regs->ecx;
   int count = regs->edx;

   if(count == 0) { regs->ebx = 0; return; }
   regs->ebx = -1;
   if(count < 0) return;
   
   kobj_inst_t *inst = api_get_file_inst(handle, KOBJ_RIGHT_READ, NULL);
   fs_file_t *file = inst ? inst->data : NULL;
   if(!file || !file->active) {
      debug_printf("api_read: fd inactive\n");
      return;
   }

   if(file->type == FS_TYPE_FILE) {
      int maxsize = api_validate_maxsize(buf, count, 1);
      if(maxsize < 0 || (count > 0 && maxsize == 0)) {
         debug_printf("api_read: invalid buffer\n");
         return;
      }
      count = maxsize;
   } else if(file->type != FS_TYPE_TERM && file->type != FS_TYPE_PIPE) {
      debug_printf("api_read: invalid fd type\n");
      return;
   }

   kobj_add_ref(inst); // read may yield
   int result = fs_read(file, buf, count, task->task_id);

   regs->ebx = result;
   if(result == FS_BLOCKING) {
      if(file->type == FS_TYPE_PIPE && file->pipe) {
         if(count >= FS_PIPE_BUF_SIZE)
            count = FS_PIPE_BUF_SIZE;
         int maxsize = api_validate_maxsize(buf, count, 1);
         if(maxsize < 0 || (count > 0 && maxsize == 0)) {
            debug_printf("api_read: invalid buffer\n");
            kobj_release_ref(inst);
            return;
         }
         file->pipe->read_buf = buf;
         file->pipe->read_size = maxsize;
      }
      task_pause(task, PAUSE_READ);
      task_interrupt_set(-1, true); // yield once the syscall finishes
   }
   if(result > 0 && file->type == FS_TYPE_PIPE && file->pipe) {
      int writer_task = file->pipe->write_waiting_task;
      if(writer_task >= 0) {
         if(fs_pipe_wake_writer(file->pipe))
            task_interrupt_set(writer_task, true); // run writer once the syscall finishes
      }
   }

   kobj_release_ref(inst);
}

void api_read_dir(registers_t *regs) {
   // IN: ebx - char *path
   // IN: ecx - count (max entries to read)
   // IN: edx - fs_dir_entry_t *buffer
   // OUT: ebx - total number of entries
   char *path = (char*)regs->ebx;
   int count = regs->ecx;
   fs_dir_entry_t *out = (fs_dir_entry_t *)regs->edx;
   if(count < 0 || count > 10000 || api_validate_str(path, 256) < 0) {
      regs->ebx = -1;
      return;
   }
   uint32_t entries_size = sizeof(fs_dir_entry_t)*count;
   if(!api_validate_mem(out, entries_size, true)) {
      debug_printf("api_read_dir: mem at 0x%h needed to be >= %u\n", out, entries_size);
      regs->ebx = -1;
      return;
   }
   regs->ebx = fs_read_dir(path, out, count, get_current_task());
}

void api_write(registers_t *regs) {
   // IN: ebx - int fd
   // IN: ecx - uint8_t *buffer
   // IN: edx - size_t size
   // OUT: ebx - size_t bytes written
   task_state_t *task = get_current_task_state();
   int handle = regs->ebx;
   uint8_t *buffer = (uint8_t*)regs->ecx;
   int size = (int)regs->edx;
   int maxsize = api_validate_maxsize(buffer, size, 0);
   regs->ebx = -1;
   if(maxsize < 0 || (size > 0 && maxsize == 0)) {
      debug_printf("api_write: invalid buffer\n");
      return;
   }

   kobj_inst_t *inst = api_get_file_inst(handle, KOBJ_RIGHT_WRITE, NULL);
   fs_file_t *file = inst ? inst->data : NULL;
   if(!file || !file->active) {
      debug_printf("api_write: fd inactive\n");
      return;
   }

   kobj_add_ref(inst); // write may yield
   int result = fs_write(file, buffer, maxsize, task->task_id);

   regs->ebx = result;

   if(result == FS_WRITE_WAIT && file->type == FS_TYPE_PIPE && file->pipe) {
      file->pipe->write_buf = buffer;
      file->pipe->write_size = maxsize;
      task_pause(task, PAUSE_READ);
      task_interrupt_set(-1, true); // yield once the syscall finishes
   }

   if(result > 0 && file->type == FS_TYPE_PIPE && file->pipe) {
      int reader_task = file->pipe->read_waiting_task;
      if(reader_task >= 0) {
         if(fs_pipe_wake_reader(file->pipe))
            task_interrupt_set(reader_task, true); // run reader once the syscall finishes
      }
   }

   kobj_release_ref(inst);
}

void api_fsize(registers_t *regs) {
   // IN: ebx - int fd
   // OUT: ebx - filesize
   int handle = regs->ebx;
   regs->ebx = -1;
   kobj_inst_t *inst = api_get_file_inst(handle, KOBJ_RIGHT_READ|KOBJ_RIGHT_WRITE, NULL);
   fs_file_t *file = inst ? inst->data : NULL;
   if(!file || !file->active) {
      debug_printf("api_fsize: fd inactive\n");
      return;
   }
   regs->ebx = fs_filesize(file);
}

void api_fpsize(registers_t *regs) {
   // IN: ebx - char *path
   // OUT: ebx - filesize
   char *path = (char*)regs->ebx;
   if(api_validate_str(path, 256) < 0) {
      regs->ebx = -1;
      return;
   }
   regs->ebx = fs_filesize_path(path);
}

void api_mkdir(registers_t *regs) {
   // IN: ebx - dir path
   // OUT: ebx - bool success
   char *path = (char*)regs->ebx;
   if(api_validate_str(path, 256) < 0) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = fs_mkdir(path);
}

void api_unlink(registers_t *regs) {
   // IN: ebx - file path
   // OUT: ebx - bool success
   char *path = (char*)regs->ebx;
   if(api_validate_str(path, 256) < 0) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = fs_unlink(path);
}

void api_rmdir(registers_t *regs) {
   // IN: ebx - dir path
   // OUT: ebx - bool success
   char *path = (char*)regs->ebx;
   if(api_validate_str(path, 256) < 0) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = fs_rmdir(path);
}

void api_rename(registers_t *regs) {
   // IN: ebx - old path
   // IN: ecx - new name
   // OUT: ebx - bool success
   char *old_path = (char*)regs->ebx;
   char *new_path = (char*)regs->ecx;
   if(api_validate_str(old_path, 256) < 0
   || api_validate_str(new_path, 256) < 0) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = fs_rename(old_path, new_path);
}

void api_new_file(registers_t *regs) {
   // IN: ebx - file path
   // OUT: ebx - int fd / -1 on error
   char *path = (char*)regs->ebx;
   process_t *process = get_current_task_state()->process;
   regs->ebx = -1;
   if(api_validate_str(path, 256) < 0) {
      debug_printf("api_new_file: invalid path\n");
      return;
   }
   kobj_handle_t h = fs_new(process, path, 0);
   if(h < 0) {
      debug_printf("api_new_file: error\n");
      return;
   }
   regs->ebx = h;
}

void api_seek(registers_t *regs) {
   // IN: ebx - int fd
   // IN: ecx - int offset
   // IN: edx - int type
   // OUT: pos
   int handle = regs->ebx;
   int offset = regs->ecx;
   int type = regs->edx;
   regs->ebx = -1;
   kobj_inst_t *inst = api_get_file_inst(handle, KOBJ_RIGHT_READ|KOBJ_RIGHT_WRITE, NULL);
   fs_file_t *file = inst ? inst->data : NULL;
   if(!file || !file->active) {
      debug_printf("api_seek: fd inactive\n");
      return;
   }
   regs->ebx = fs_seek(file, offset, type);
}

void api_create_scrollbar(registers_t *regs) {
   // IN: ebx - callback (int deltaY, int offsetY)
   // IN: ecx - window cindex
   gui_window_t *window = api_get_cwindow(regs->ecx);
   if(!window) return;
   window_create_scrollbar(window, (void*)regs->ebx);
}

void api_set_scrollable_height(registers_t *regs) {
   // IN: ebx - height
   // IN: ecx - window cindex
   // OUT: ebx - new window width (not including scrollbar)
   gui_window_t *window = api_get_cwindow(regs->ecx);
   if(!window) return;
   task_state_t *task = get_current_task_state();
   bool was_in_routine = task->routine != E_NONE;
   window_set_scrollable_height(regs, window, regs->ebx); // fires resize callback
   api_return_regs(regs, task, was_in_routine)->ebx = window->width - (window->scrollbar && window->scrollbar->visible ? 14 : 0);
}

void api_scroll_to(registers_t *regs) {
   // IN: ebx - y
   // IN: ecx - window cindex
   window_scroll_to(regs, api_get_cwindow(regs->ecx), regs->ebx);
}

void api_set_window_size(registers_t *regs) {
   // IN: ebx width
   // IN: ecx height
   // IN: edx window
   // doesn't call resize function
   int width = regs->ebx;
   int height = regs->ecx + TITLEBAR_HEIGHT;
   int w = regs->edx;

   if(width < 20 || height < 20) return;

   gui_window_t *window = api_get_cwindow(w);
   if(!window) return;
   rect_t old_bounds = {.w = window->width + 3, .h = window->height + 3, .x = window->x - 1, .y = window->y - 1};
   bool minimised = window->minimised;
   if(!minimised) {
      window->minimised = true;
      windowmgr_redraw_rect(old_bounds);
      window->minimised = false;
   }
   window_resize(regs, window, width, height, false);
   if(minimised) return;
   window_draw_outline(window, true);
   window->needs_redraw = true;
   window_draw(window, true);
}

void api_get_font_info(registers_t *regs) {
   // OUT: ebx: system font width
   // OUT: ecx: system font height
   // OUT: edx: system font padding
   regs->ebx = getFont()->width;
   regs->ecx = getFont()->height;
   regs->edx = getFont()->padding;
}

void api_create_window(registers_t *regs) {
   // IN ebx: width
   // IN ecx: height
   // OUT ebx: child index (-1 for main, -2 on failure)
   int width = regs->ebx;
   int height = regs->ecx;
   if(width < 50) width = 50;
   if(height < 50) height = 50;

   gui_window_t *parent = api_get_window();
   // todo: reuse slots
   if(parent && parent->child_count == W_CHILDCOUNT) {
      regs->ebx = -2;
      return;
   }
   int i = windowmgr_add();
   if(i < 0) {
      regs->ebx = -2;
      return;
   }
   gui_window_t *newwindow = getWindow(i);
   window_removefuncs(newwindow);
   int r;
   if(parent) {
      r = parent->child_count;
      parent->children[r] = newwindow;
      parent->child_count++;
      newwindow->parent = parent;
   } else {
      get_current_task_state()->process->window = i;
      r = -1;
   }
   window_resize(regs, newwindow, width, height, true);
   windowmgr_focus_swap(NULL);
   setSelectedWindowIndex(i);
   window_draw_outline(newwindow, false);
   regs->ebx = r;
}

void api_close_window(registers_t *regs) {
   // IN: ebx: child index
   // OUT ebx: bool success
   int cindex = regs->ebx;
   gui_window_t *mainwindow = api_get_window();
   if(!mainwindow) {
      regs->ebx = 0;
      return;
   }
   int w = get_current_task_state()->process->window;
   if(cindex == -1) {
      // close main window and all children without killing task
      window_close(w, false);
      gui_redrawall();
      regs->ebx = 1;
      return;
   }
   // close child window
   if(cindex < 0 || cindex >= mainwindow->child_count) {
      regs->ebx = 0;
      return;
   }
   gui_window_t *window = mainwindow->children[cindex];
   int index = get_window_index_from_pointer(window);
   window->minimised = true;
   rect_t old_bounds = {.w = window->width + 3, .h = window->height + 3, .x = window->x - 1, .y = window->y - 1};
   windowmgr_redraw_rect(old_bounds);
   window_close(index, false);
   mainwindow->children[cindex] = NULL;
   if(!getSelectedWindow())
      window_minimise(mainwindow, false);
   regs->ebx = 1;
}

void api_create_thread(registers_t *regs) {
   // IN: ebx: location of routine to invoke for new thread
   // OUT: ebx: task index, -1 on failure

   int task_index = get_free_task_index();
   if(task_index == -1) {
      regs->ebx = -1;
      return;
   }

   task_state_t *parent = get_current_task_state();

   int thread_i = create_task_entry(task_index, regs->ebx, parent->process->prog_size, parent->process->privileged, parent->process);
   if(thread_i < 0) {
      regs->ebx = -1;
      task_unreserve(task_index);
      return;
   }
   task_state_t *task = &gettasks()[task_index];
   if(!task_map_stack(task, thread_i)) {
      // release the thread slot claimed by create_task_entry
      parent->process->threads[thread_i] = NULL;
      parent->process->no_threads--;
      task_unreserve(task_index);
      regs->ebx = -1;
      return;
   }

   // copy over essential fields
   task->registers.ds = USR_DATA_SEG | 3;
   task->registers.cs = USR_CODE_SEG | 3; // user code segment
   task->registers.ss = USR_DATA_SEG | 3;
   task->registers.eflags = regs->eflags;
   task->enabled = true;

   regs->ebx = task_index;
}

void api_kill_task(registers_t *regs) {
   // IN: ebx: task index
   // IN: ecx: handle or -1 (escalated)
   // OUT: ebx: bool success
   task_state_t *caller = get_current_task_state();
   int index = regs->ebx;
   handle_t h = regs->ecx;
   regs->ebx = 0;
   task_state_t *task = index >= 0 && index < TOTAL_TASKS ? &gettasks()[index] : NULL;
   if(!task || !task->enabled) return;
   // check permission
   if(task->process != caller->process && !caller->process->privileged && !check_process_handle_access(caller->process, task->process, h))
      return;
   end_result_t r = end_task(index, regs, END_STATUS_KILLED_SYSCALL);
   api_write_regs(regs, caller)->ebx = r != END_FAILED; // done or deferred (ends after its syscall). allows ending current task (end_task switched task)
}

void api_set_setting(registers_t *regs) {
   // IN: ebx: int setting
   // IN: ecx: value
   // OUT: ebx: 0 = success, -1 failure

   windowmgr_settings_t *settings = windowmgr_get_settings();

   api_setting_t setting = regs->ebx;
   bool privileged = get_current_task_state()->process->privileged;
   regs->ebx = -1;
   if(!privileged) return;

   switch(setting) {
      case SETTING_DESKTOP_BGIMG_ENABLED:
         settings->desktop_bgimg_enabled = (bool)regs->ecx;
         gui_redrawall();
         break;
      case SETTING_DESKTOP_BGIMG_PATH: {
         char *path = (char*)regs->ecx;
         if(api_validate_str(path, 256) < 0)
            return;
         int fsize;
         uint8_t *img = fs_read_file_kernel(path, &fsize);
         if(!img) return;
         strncpy(settings->desktop_bgimg, path, sizeof(settings->desktop_bgimg));
         desktop_setbgimg(img, fsize);
         break;
      }
      case SETTING_DESKTOP_ENABLED:
         settings->desktop_enabled = (bool)regs->ecx;
         gui_redrawall();
         break;
      case SETTING_SYS_FONT_PATH: {
         char *path = (char*)regs->ecx;
         if(api_validate_str(path, 256) < 0)
            return;
         int fsize;
         fontfile_t *file = (fontfile_t*)fs_read_file_kernel(path, &fsize);
         if(!file) return;
         bool loaded = font_validate(file, fsize) && font_load(file);
         kfree(file);
         if(!loaded) return;
         strncpy(settings->font_path, path, sizeof(settings->font_path));
         gui_redrawall();
         break;
      }
      case SETTING_THEME_TYPE:
         settings->theme = (int)regs->ecx;
         gui_redrawall();
         break;
      case SETTING_WIN_BGCOLOUR:
         settings->default_window_bgcolour = (uint16_t)regs->ecx;
         break;
      case SETTING_WIN_TITLEBARCOLOUR2:
         settings->titlebar_colour2 = (uint16_t)regs->ecx;
         break;
      case SETTING_WIN_TITLEBARCOLOUR:
         settings->titlebar_colour = (uint16_t)regs->ecx;
         break;
      case SETTING_WIN_TXTCOLOUR:
         settings->default_window_txtcolour = (uint16_t)regs->ecx;
         break;
      case SETTING_BGCOLOUR:
         extern uint16_t gui_bg;
         gui_bg = (uint16_t)regs->ecx;
         gui_redrawall();
         break;
      case SETTING_SYS_FONT_PADDING:
         set_font_padding(regs->ecx);
         gui_redrawall();
         break;
      case SETTING_THEME_GRADIENTSTYLE:
         settings->titlebar_gradientstyle = (int)regs->ecx;
         break;
      case SETTING_MOUSE_SPEED:
         extern int gui_mouse_speed;
         gui_mouse_speed = (int)regs->ecx;
         if(gui_mouse_speed < 1)
            gui_mouse_speed = 1;
         if(gui_mouse_speed > 200)
            gui_mouse_speed = 200;
         break;
      case SETTING_MOUSE_WRAP:
         extern bool gui_mouse_wrap;
         gui_mouse_wrap = (int)regs->ecx;
         break;
      default:
         regs->ebx = -1;
         return;
   }

   regs->ebx = 0;
}

void api_get_setting(registers_t *regs) {
   // IN ebx - setting
   // IN ecx - buffer for str reads
   // OUT ebx - value or bool for str reads
   windowmgr_settings_t *settings = windowmgr_get_settings();
   int setting = regs->ebx;
   bool string_read = setting == SETTING_DESKTOP_BGIMG_PATH || setting == SETTING_SYS_FONT_PATH;
   if(string_read) {
      // validate str
      char *out_str = (char*)regs->ecx;
      if(!api_validate_mem(out_str, WM_SETTING_STR_LEN, true)) {
         regs->ebx = 0;
         return;
      }
      char *src_str = setting == SETTING_DESKTOP_BGIMG_PATH ? settings->desktop_bgimg : settings->font_path;
      strcpy(out_str, src_str);
      regs->ebx = 1;
      return;
   }

   switch(regs->ebx) {
      case SETTING_DESKTOP_ENABLED:
         regs->ebx = (uint32_t)settings->desktop_enabled;
         break;
      case SETTING_THEME_TYPE:
         regs->ebx = (uint32_t)settings->theme;
         break;
      case SETTING_WIN_BGCOLOUR:
         regs->ebx = (uint32_t)settings->default_window_bgcolour;
         break;
      case SETTING_WIN_TITLEBARCOLOUR2:
         regs->ebx = (uint32_t)settings->titlebar_colour2;
         break;
      case SETTING_WIN_TITLEBARCOLOUR:
         regs->ebx = (uint32_t)settings->titlebar_colour;
         break;
      case SETTING_WIN_TXTCOLOUR:
         regs->ebx = (uint32_t)settings->default_window_txtcolour;
         break;
      case SETTING_BGCOLOUR:
         extern uint16_t gui_bg;
         regs->ebx = (uint32_t)gui_bg;
         break;
      case SETTING_SYS_FONT_PADDING:
         regs->ebx = (uint32_t)getFont()->padding;
         break;
      case SETTING_THEME_GRADIENTSTYLE:
         regs->ebx = (uint32_t)settings->titlebar_gradientstyle;
         break;
      case SETTING_MOUSE_SPEED:
         extern int gui_mouse_speed;
         regs->ebx = (uint32_t)gui_mouse_speed;
         break;
      case SETTING_MOUSE_WRAP:
         extern bool gui_mouse_wrap;
         regs->ebx = (uint32_t)gui_mouse_wrap;
         break;
      default:
         regs->ebx = -1;
         return;
   }
}

void api_get_window_setting(registers_t *regs) {
   // IN: ebx setting index
   // IN: ecx window
   // OUT: ebx value
   gui_window_t *window = api_get_cwindow(regs->ecx);
   if(!window) return;
   switch(regs->ebx) {
      case W_SETTING_BGCOLOUR:
         regs->ebx = window->bgcolour;
         break;
      case W_SETTING_TXTCOLOUR:
         regs->ebx = window->txtcolour;
         break;
   }
}

void api_set_window_setting(registers_t *regs) {
   // IN: ebx setting index
   // IN: ecx value
   // IN: edx window
   gui_window_t *window = api_get_cwindow(regs->edx);
   if(!window) return;
   switch(regs->ebx) {
      case W_SETTING_BGCOLOUR:
         window->bgcolour = regs->ecx;
         break;
      case W_SETTING_TXTCOLOUR:
         window->txtcolour = regs->ecx;;
         break;
   }
}

void api_set_window_position(registers_t *regs) {
   // IN: ebx x
   // IN: ecx y
   // IN: edx window
   gui_window_t *window = api_get_cwindow(regs->edx);
   if(!window) return;
   rect_t old_bounds = {.w = window->width + 3, .h = window->height + 3, .x = window->x - 1, .y = window->y - 1};
   int x = regs->ebx;
   int y = regs->ecx;
   if(x < 0) x = 0;
   if(y < MENUBAR_HEIGHT) y = MENUBAR_HEIGHT;
   if(x > (int)gui_get_width() - window->width)
      x = (int)gui_get_width() - window->width;
   if(y > (int)gui_get_height() - window->height - TOOLBAR_HEIGHT)
      y = (int)gui_get_height() - window->height - TOOLBAR_HEIGHT;
   window->x = x;
   window->y = y;
   if(window->minimised) return;
   windowmgr_redraw_rect(old_bounds);
   window_draw_outline(window, true);
   window->needs_redraw = true;
   window_draw(window, true);

}

void api_get_window_position(registers_t *regs) {
   // IN: ebx window
   // OUT: ebx x
   // OUT: ecx y
   gui_window_t *window = api_get_cwindow(regs->ebx);
   if(!window) return;
   regs->ebx = window->x;
   regs->ecx = window->y;
}

void api_set_window_minimised(registers_t *regs) {
   // IN: ebx bool minimised
   // IN: ecx window
   gui_window_t *window = api_get_cwindow(regs->ecx);
   if(!window) return;
   window_minimise(window, (bool)regs->ebx);
}

void api_focus_task(registers_t *regs) {
   // IN: ebx taskid
   int taskid = regs->ebx;
   if(taskid < 0 || taskid >= TOTAL_TASKS) return;
   task_state_t *task = &gettasks()[taskid];
   if(!task->enabled || !task->process) return;
   if(task->process->window < 0 || task->process->window >= MAX_WINDOWS) return;
   gui_window_t *window = getWindow(task->process->window);
   if(window->closed) return;
   window_minimise(window, false);
}

void api_get_taskid(registers_t *regs) {
   // OUT: ebx taskid
   regs->ebx = get_current_task();
}

void api_get_tasks(registers_t *regs) {
   // IN: ebx - api_task_t *buffer
   // IN: ecx - count (max tasks to read)
   // OUT: ebx total tasks, -1 on fail
   api_task_t *buffer = (api_task_t*)regs->ebx;
   int count = regs->ecx;
   if(count > TOTAL_TASKS)
      count = TOTAL_TASKS;
   int size = count*sizeof(api_task_t);
   if(!api_validate_mem(buffer, size, true)) {
      regs->ebx = -1;
      return;
   }
   int read = 0;
   for(int i = 0; i < TOTAL_TASKS; i++) {
      task_state_t *task_state = &gettasks()[i];
      if(!task_state->enabled) continue;
      if(read >= count) {
         read++;
         continue;
      }
      api_task_t *api_task = &buffer[read++];
      memset(api_task, 0, sizeof(api_task_t));
      api_task->id = task_state->task_id;
      api_task->uid = task_state->task_uid;
      api_task->enabled = task_state->enabled;
      api_task->paused = task_state->paused;
      api_task->ticks = task_state->ticks;
      if(!task_state->process || task_state->process->no_threads == 0)
         continue;
      api_task->parentid = task_state->process->threads[0]->task_id;
      if(api_task->id != api_task->parentid)
         continue; // child process
      // parent thread
      process_t *process = task_state->process;
      api_task->process_uid = process->uid;
      api_task->heap_start = process->heap_start;
      api_task->heap_end = process->heap_end;
      api_task->prog_start = process->prog_start;
      api_task->prog_entry = process->prog_entry;
      api_task->prog_size = process->prog_size;
      api_task->vmem_start = process->vmem_start;
      api_task->vmem_end = process->vmem_start;
      api_task->no_allocated = process->vm_space.no_allocated;
      api_task->privileged = process->privileged;
      strcpy(api_task->working_dir, process->working_dir);
      strcpy(api_task->exe_path, process->exe_path);
      if(process->window > -1 && !getWindow(process->window)->closed)
         strcpy(api_task->main_window_name, getWindow(process->window)->title);
      else
         strcpy(api_task->main_window_name, "");
   }
   regs->ebx = read;
}

void api_sleep_callback(void *msg) {
   uint32_t task_uid = (uint32_t)msg;
   task_state_t *tasks = gettasks();
   for(int i = 0; i < TOTAL_TASKS; i++) {
      task_state_t *task = &tasks[i];
      if(!task->enabled || task->task_uid != task_uid) continue;
      task_resume(task);
      task_interrupt_set(i, true); // wake
      return;
   }
}

void api_sleep(registers_t *regs) {
   // IN: ebx - ms
   extern int timer_hz;
   uint32_t ms = regs->ebx;
   int ticks = (timer_hz * ms) / 1000;
   task_state_t *task = get_current_task_state();
   task_pause(task, PAUSE_SLEEP);
   events_add(ticks, &api_sleep_callback, (void*)task->task_uid, -1);
   task_interrupt_set(-1, true); // yield once the syscall finishes
}

void api_get_timer_tick(registers_t *regs) {
   // OUT: ebx - tick
   regs->ebx = get_timer_tick();
}

void api_pipe(registers_t *regs) {
   // OUT: ebx - success
   // OUT: ecx - read fd
   // OUT: edx - write fd
   process_t *process = get_current_task_state()->process;
   kobj_handle_t read_h, write_h;
   regs->ebx = 0;
   regs->ecx = -1;
   regs->edx = -1;
   if(!fs_create_pipe(process, &read_h, &write_h)) {
      debug_printf("api_pipe: couldn't create fds\n");
      return;
   }
   regs->ebx = 1;
   regs->ecx = read_h;
   regs->edx = write_h;
}

void api_unpause(registers_t *regs) {
   // IN: ebx - task id
   // IN: ecx - process handle
   // OUT: ebx - task is unpaused or pause is pending
   int task_id = regs->ebx;
   regs->ebx = 0;
   if(task_id < 0 || task_id >= TOTAL_TASKS) {
      debug_printf("api_unpause: invalid task id\n");
      return;
   }
   task_state_t *task = &gettasks()[task_id];
   if(task->paused && task->pause_reason != PAUSE_LAUNCH && task->pause_reason != PAUSE_SNOOZE) {
      debug_printf("Couldn't unpause task %i - paused for reason %i\n", task->task_id, task->pause_reason);
      return;
   }
   task_state_t *caller = get_current_task_state();
   handle_t h = regs->ecx;
   // check permission
   if(task->process != caller->process && !caller->process->privileged && !check_process_handle_access(caller->process, task->process, h))
      return;

   regs->ebx = 1;
   if(!task->paused) {
      task->wake_pending = true; // latch it for the next snooze
      return;
   }
   task_resume(task);
   task_interrupt_set(task_id, true); // run it once the syscall finishes
}

// duplicate handle - hdup
void api_dup_handle(registers_t *regs) {
   // IN: ebx - handle
   // IN: ecx - rights mask
   // OUT: ebx - new handle / -1 on error
   handle_t h = regs->ebx;
   uint32_t mask = regs->ecx;
   regs->ebx = -1;
   process_t *process = get_current_task_state()->process;
   h = process_resolve_handle(process, h);
   if(h < 0 || !mask) return;
   handle_t new_h = process_copy_kobj(process, process, h, mask);
   regs->ebx = new_h < 0 ? -1 : new_h;
}

// hinfo
void api_handle_info(registers_t *regs) {
   // IN: ebx handle
   // OUT: ebx type (-1 for not found)
   // OUT: ecx rights
   handle_t h = regs->ebx;
   regs->ebx = -1;
   process_t *process = get_current_task_state()->process;
   h = process_resolve_handle(process, h);
   if(h < 0) return;
   kobj_ref_t *ref = process_get_kobj(process, h);
   if(!ref) return;
   regs->ebx = ref->inst->obj->type;
   regs->ecx = ref->rights;
}

void api_close(registers_t *regs) {
   process_t *p = get_current_task_state()->process;
   int fd = regs->ebx;
   kobj_handle_t h = fd;
   if(fd >= 0 && fd <= 2) {
      h = p->stdio[fd];
      p->stdio[fd] = -1;
   }
   regs->ebx = (h >= 0 && process_release_kobj(p, h)) ? 0 : -1;
}

void api_get_time(registers_t *regs) {
   // OUT: ebx - seconds since midnight
   regs->ebx = get_seconds();
}

void api_get_date(registers_t *regs) {
   // OUT: ebx - day
   // OUT: ecx - month
   // OUT: edx - year
   // OUT: esi - weekday
   time_t t = get_time();
   regs->ebx = t.day;
   regs->ecx = t.month;
   regs->edx = t.year;
   regs->esi = t.weekday;
}

void api_futex_wait(registers_t *regs) {
   // IN: ebx - addr
   // IN: ecx - expected value at addr
   // OUT: ebx - 0 on wake, 1 for no match/no block, -1 on error
   void *addr = (void*)regs->ebx;
   uint32_t expected = regs->ecx;
   int result = futex_wait(addr, expected);
   if(result == FUTEX_WAIT_BLOCK) {
      task_pause(get_current_task_state(), PAUSE_FUTEX);
      regs->ebx = 0;
      task_interrupt_set(-1, true); // yield once the syscall finishes
   }
   if(result == FUTEX_WAIT_FAIL) {
      debug_printf("futex_wait: failed to read futex value\n");
      regs->ebx = -1;
   }
   if(result == FUTEX_WAIT_NOBLOCK) {
      regs->ebx = 1;
   }
}

void api_futex_wake(registers_t *regs) {
   // IN: ebx - addr
   futex_wake((void*)regs->ebx);
}

void api_shared_create(registers_t *regs) {
   // IN: ebx - size
   // OUT: ebx - handle, -1 on fail
   int size = regs->ebx;
   regs->ebx = -1;
   if(size < 0) return;
   kobj_handle_t h = shared_create(get_current_task_state()->process, size);
   regs->ebx = h;
}

void api_map(registers_t *regs) {
   // IN: ebx - handle
   // IN: ecx - index
   // OUT: ebx - addr or NULL
   int handle = regs->ebx;
   int index = regs->ecx;
   regs->ebx = 0;
   process_t *process = get_current_task_state()->process;
   kobj_ref_t *ref = process_get_kobj(process, handle);
   if(!ref) {
      debug_printf("api_map: handle not found\n");
      return;
   }
   regs->ebx = process_map_kobj(process, ref, index);
}

void api_unmap(registers_t *regs) {
   // IN: ebx - addr
   // OUT: ebx - success
   process_t *process = get_current_task_state()->process;
   uint32_t addr = regs->ebx;
   vm_region_t *region = process_find_vm(process, addr);
   if(!region || !(region->type == VM_KOBJ || region->type == VM_HEAP)) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = process_unmap_vm(process, addr);
}

// hcontrol
void api_control_handle(registers_t *regs) {
   // IN: ebx - kobj handle
   // IN: ecx - operation
   // IN: edx - arg
   // OUT: ebx - bool success
   // OUT: ecx - uint32 out val
   kobj_handle_t h = regs->ebx;
   int op = regs->ecx;
   uint32_t arg = regs->edx;
   regs->ebx = 0;
   regs->ecx = 0;
   process_t *process = get_current_task_state()->process;
   kobj_ref_t *ref = process_get_kobj(process, h);
   if(!ref) return;
   if(!(ref->rights & KOBJ_RIGHT_CONTROL)) return;
   kobj_inst_t *inst = ref->inst;
   if(!inst->obj->control_func) return;
   uint32_t out = 0;
   bool result = inst->obj->control_func(inst, process, op, arg, &out);
   regs->ebx = result;
   regs->ecx = out;
}

void api_pci_connect(registers_t *regs) {
   // IN: ebx - vendor
   // IN: ecx - device id
   // OUT: ebx - handle
   process_t *process = get_current_task_state()->process;
   uint32_t vendor = regs->ebx;
   uint32_t device = regs->ecx;
   regs->ebx = -1;
   if(!process->privileged) {
      debug_printf("api_pci_connect: denied for unprivileged task\n");
      return;
   }
   regs->ebx = pci_connect(process, vendor, device);
}

void api_pci_exists(registers_t *regs) {
   // IN: ebx - vendor
   // IN: ecx - device id
   // OUT: bool exists
   process_t *process = get_current_task_state()->process;
   if(!process->privileged) {
      debug_printf("api_pci_exists: denied for unprivileged task\n");
      regs->ebx = 0;
      return;
   }

   regs->ebx = (pci_find_device(regs->ebx, regs->ecx) != NULL);
}

void api_dma(registers_t *regs) {
   // IN: ebx - size
   // OUT: ebx - (kobj) handle
   // OUT: ecx - physical addr
   // todo: on newer processors use iommu
   process_t *process = get_current_task_state()->process;
   int size = regs->ebx;
   regs->ebx = -1;
   regs->ecx = 0;
   if(size < 0) return;
   if(!process->privileged) {
      debug_printf("api_dma: denied for unprivileged task\n");
      return;
   }
   uint32_t paddr;
   kobj_handle_t h = dma_create(size, process, &paddr);
   if(h < 0) return;
   regs->ebx = h;
   regs->ecx = paddr;
}

void api_timer_create(registers_t *regs) {
   // IN: ebx - port handle
   // IN: ecx - delta
   // IN: edx - repeat
   // OUT: ebx - handle, -1 on fail
   handle_t port_h = regs->ebx;
   int delta = regs->ecx;
   bool repeat = regs->edx;
   process_t *process = get_current_task_state()->process;

   regs->ebx = -1;
   
   if(delta <= 0) return;

   kobj_ref_t *ref = process_get_kobj_type(process, port_h, KOBJ_PORT);
   if(!ref) return;
   //if(!(ref->rights & KOBJ_RIGHT_CONTROL)) return;
   kobj_handle_t h = timer_create(process, ref->inst, delta, repeat);
   regs->ebx = h;
}

// hrelease
void api_close_handle(registers_t *regs) {
   // IN: ebx - kobj_handle
   // OUT: ebx - success
   kobj_handle_t h = regs->ebx;
   process_t *process = get_current_task_state()->process;
   regs->ebx = process_release_kobj(process, h);
}

void api_escalate_do(void *dialog) {
   // OUT: ebx - bool success
   window_popup_dialog_t *d = (window_popup_dialog_t*)dialog;

   task_state_t *task = &gettasks()[d->task_id];
   if(task->enabled && task->process && task->process->uid == d->process_uid) {
      debug_printf("Escalating process %u\n", d->process_uid);
      task->process->privileged = true;
      task->registers.ebx = 1;
      task_resume(task);
      wm_event_defer_yield(task->task_id);
   } else {
      debug_printf("Couldn't escalate: requesting task ended\n");
   }
}

// escalate close action - deny request by default
void api_escalate_dismiss(void *dialog, void *regs) {
   (void)regs;
   window_popup_dialog_t *d = (window_popup_dialog_t*)dialog;
   task_state_t *task = &gettasks()[d->task_id];
   if(task->enabled && task->process && task->process->uid == d->process_uid) {
      debug_printf("Escalation dismissed - denying process %u\n", d->process_uid);
      task->registers.ebx = 0;
      task_resume(task);
      wm_event_defer_yield(task->task_id);
   } else {
      debug_printf("Couldn't deny: requesting task ended\n");
   }
}

void api_escalate_cancel(void *windowobj, int x, int y) {
   (void)windowobj;
   (void)x;
   (void)y;
   window_popup_dialog_t *dialog = getSelectedWindow()->state;
   debug_printf("Denied escalating process %u\n", dialog->process_uid);
   dialog->answered = true;

   task_state_t *task = &gettasks()[dialog->task_id];
   if(task->enabled && task->process && task->process->uid == dialog->process_uid) {
      task->registers.ebx = 0;
      task_resume(task);
   } else {
      debug_printf("Couldn't escalate: requesting task ended\n");
   }
   window_close(getSelectedWindowIndex(), false); // dialog free'
   gui_redrawall();
}

void api_escalate(registers_t *regs) {
   // escalate process privilege
   // used for trusted drivers as this gives access to:
   // api_pci_connect, api_pci_exists, api_dma
   // OUT: ebx - bool success
   task_state_t *task = get_current_task_state();
   if(task->process->privileged) {
      debug_printf("already privileged\n");
      regs->ebx = 1;
      return;
   }
   
   // show dialog
   int popup = windowmgr_add();
   if(popup < 0) {
      regs->ebx = 0;
      return;
   }
   char buffer[512];
   sprintf(buffer, "Process %u wants privilege escalation", task->process->uid);
   window_popup_dialog_t *dialog = window_popup_dialog(getWindow(popup), NULL, buffer);
   dialog->callback_func = &api_escalate_do;
   dialog->dismiss_func = &api_escalate_dismiss; // closing dialog window = deny
   dialog->wo_okbtn->x = 75;
   dialog->process_uid = task->process->uid;
   dialog->task_id = task->task_id;
   window_create_button(getWindow(popup), 135, 45, "Deny", &api_escalate_cancel);
   strcpy(getWindow(popup)->title, "Escalate Process");
   strcpy(dialog->wo_okbtn->text, "Grant");
   window_minimise(getWindow(popup), false);

   task_pause(task, PAUSE_ESCALATE);
   task_interrupt_set(-1, true); // yield once the syscall finishes
}

void api_create_port(registers_t *regs) {
   // IN: ebx - name (broadcast) or NULL for private
   // IN: ecx - client reserves queue slot for response from server (no blocks)
   // OUT: ebx - status (0 for succes)
   // OUT: ecx - port handle, -1 on fail
   char *name = (char*)regs->ebx;
   bool client_reserves = regs->ecx;
   regs->ecx = -1;
   if(name && api_validate_str(name, MSG_PORT_NAME_LEN) < 0) {
      regs->ebx = MSG_ERR_INVALID_BUF;
      return;
   }
   kobj_handle_t h;
   process_t *process = get_current_task_state()->process;
   int status = create_port(process, name, client_reserves, &h);
   regs->ebx = status;
   if(status < 0)
      return;
   regs->ecx = h;
}

void api_port_connect(registers_t *regs) {
   // IN: ebx - name
   // OUT: ebx - status
   // OUT: ecx - channel handle
   char *name = (char*)regs->ebx;
   if(api_validate_str(name, MSG_PORT_NAME_LEN) < 0) {
      regs->ebx = MSG_ERR_INVALID_BUF;
      regs->ecx = 0;
      return;
   }
   kobj_handle_t h;
   process_t *process = get_current_task_state()->process;
   int status = port_connect(process, name, &h);
   regs->ebx = status;
   if(status < 0)
      return;
   regs->ecx = h;
}

void api_override_msg(registers_t *regs) {
   // IN: ebx - msg func
   void *callback = (void*)regs->ebx;
   process_t *process = get_current_task_state()->process;
   process->msg_func = callback;
   // check for queued msgs
   msg_dispatch_queued(process);
}

void api_msg_read(registers_t *regs) {
   // IN: ebx - conn handle
   // IN: ecx - receive buffer
   // IN: edx - buffer size
   // OUT: ebx - bytes read, 0 if queue is empty, negative error code on fail
   // OUT: ecx - channel flags
   // OUT: edx - msg flags
   handle_t h = regs->ebx;
   uint8_t *buffer = (uint8_t*)regs->ecx;
   uint32_t size = regs->edx;
   task_state_t *task = get_current_task_state();
   if(!api_validate_mem(buffer, size, true)) {
      debug_printf("api_msg_read: validation failed\n");
      regs->ebx = MSG_ERR_INVALID_BUF;
      return;
   }

   uint32_t channel_flags;
   uint32_t msg_flags;
   int r = port_receive(task->process, h, buffer, size, &channel_flags, &msg_flags);
   registers_t *write_regs = api_write_regs(regs, task);
   write_regs->ebx = r;
   if(r >= 0) {
      write_regs->ecx = channel_flags;
      write_regs->edx = msg_flags;
   } else {
      write_regs->ecx = 0;
      write_regs->edx = 0;
   }
}

void api_msg_send(registers_t *regs) {
   // IN: ebx - conn handle
   // IN: ecx - msg_send_t *msg
   // IN: edx - flags (MSG_EXPECT_REPLY)
   // OUT: ebx - return (0 success)
   handle_t h = regs->ebx;
   msg_send_t *msg = (msg_send_t*)regs->ecx; // validated by port_send
   uint32_t flags = regs->edx;
   task_state_t *task = get_current_task_state();
   int r = port_send(regs, task, h, msg, flags);
   api_write_regs(regs, task)->ebx = r;
}

void api_snooze(registers_t *regs) {
   // pause + yield, wait for something to wake
   // can be a api_unpause, any callback, or a msg with no msg_func (ie allow polling for msgs)
   task_state_t *task = get_current_task_state();
   if(task->routine != E_NONE) {
      regs->ebx = 0;
      return;
   }
   regs->ebx = 1;
   if(task_execute_queued_subroutine(regs, get_current_task()))
      return;
   if(task->crashed) {
      task_interrupt_set(-1, true); // yield once the syscall finishes
      return; // task crashed executing subroutine
   }
   if(task->wake_pending) {
      task->wake_pending = false;
      return;
   }
   task_pause(task, PAUSE_SNOOZE);
   task_interrupt_set(-1, true); // yield once the syscall finishes
}

void api_wait_on_receive(registers_t *regs) {
   // wait until slot opens in queue for writing, aka last 'blocking' message is received
   // IN: ebx - conn handle
   // OUT: ebx - bool result
   handle_t h = regs->ebx;
   task_state_t *task = get_current_task_state();
   int r = msg_wait_on_receive(task, h); // > 0 when paused, < 0 msg_err_t
   regs->ebx = r;
   if(r > 0)
      task_interrupt_set(-1, true); // yield once the syscall finishes
}

// sync call into server
void api_msg_call(registers_t *regs) {
   // IN: ebx - conn handle
   // IN: ecx - msg_send_t *send_msg
   // IN: edx - msg_recv_t *recv_msg
   // OUT: ebx - read size (< 0 - error)
   // OUT: recv_msg - bytes_received, sent_size, handles_sent, handles_received written on reply
   handle_t conn_h = regs->ebx;
   msg_send_t *send_msg = (msg_send_t*)regs->ecx;
   msg_recv_t *recv_msg = (msg_recv_t*)regs->edx;
   // validated by msg_call
   task_state_t *task = get_current_task_state();
   int r = msg_call(task, conn_h, send_msg, recv_msg);
   if(r < 0)
      regs->ebx = r;
   // otherwise regs written on reply (and unpause)
}

void api_msg_receive(registers_t *regs) {
   // IN: ebx - port handle
   // IN: ecx - msg_recv_t *recv_msg
   // OUT: ebx - bytes read, errors negative
   // OUT: recv_msg - call_uid, bytes_received, sent_size, handles_sent, handles_received written on receive
   handle_t h = regs->ebx;
   msg_recv_t *recv_msg = (msg_recv_t*)regs->ecx; // validated by msg_receive
   task_state_t *task = get_current_task_state();
   int r = msg_receive(regs, task, h, recv_msg);
   if(r < 0)
      regs->ebx = r;
   // otherwise regs written on call (and unpause)
}

void api_msg_reply(registers_t *regs) {
   // IN: ebx - conn handle
   // IN: ecx - call uid
   // IN: edx - msg_send_t *send_msg
   // OUT: ebx - bytes written, < 0 for failure
   handle_t h = regs->ebx;
   uint32_t call_uid = regs->ecx;
   msg_send_t *send_msg = (msg_send_t*)regs->edx;
   task_state_t *task = get_current_task_state();
   // validated by msg_reply
   int r = msg_reply(regs, task, h, call_uid, send_msg);
   if(r < 0)
      regs->ebx = r;
   // otherwise regs written by msg_reply
}

// todo: fast path that combines receive and reply

void api_get_task_event_count(registers_t *regs) {
   regs->ebx = get_task_event_counter();
}

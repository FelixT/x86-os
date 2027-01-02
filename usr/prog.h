#ifndef PROG_H
#define PROG_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#include "../surface_t.h"
#include "../lib/api.h"

// crt0 externs
extern handle_t get_root() __attribute__((weak));

static inline uint16_t rgb16(uint8_t r, uint8_t g, uint8_t b) {
   // 5r 6g 5b
   return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}

static inline handle_t get_main_window() {
   handle_t h;
      asm volatile (
      "int $0x30"
      : "=b" (h)
      : "a" (API_GET_MAIN_WINDOW)
      : "cc", "memory"
   );
   return h;
}

static inline void write_str_w(char *str, handle_t window) {
   asm volatile(
      "int $0x30"
      :: "a" (API_WRITE_STRING),
      "b" ((uint32_t)str),
      "c" (window)
      : "cc", "memory"
   );
}

static inline void write_str(char *str) {
   write_str_w(str, get_main_window());
}

static inline void yield() {
   asm volatile(
      "int $0x30"
      :: "a" (API_YIELD)
      : "cc", "memory"
   );
}

static inline bool hcontrol(handle_t h, int operation, uint32_t arg, uint32_t *out) {
   bool success;
   uint32_t out_val;
   asm volatile(
      "int $0x30"
      : "=b" (success),
      "=c" (out_val)
      : "a" (API_CONTROL_HANDLE),
      "b" (h),
      "c" (operation),
      "d" (arg)
      : "cc", "memory"
   );

   if(out)
      *out = out_val;
   return success;
}

static inline surface_t get_surface_w(handle_t window) {
   surface_t surface;
   asm volatile (
      "int $0x30"
      : "=b" (surface.buffer), "=c" (surface.width), "=d" (surface.height)
      : "a" (API_RETURN_FRAMEBUFFER),
      "b" (window)
      : "cc", "memory"
   );
   surface.pitch = surface.width; // window buffers are always tightly packed
   return surface;
}

static inline surface_t get_surface() {
   return get_surface_w(get_main_window());
}

static inline void redraw_w(handle_t w) {
   asm volatile(
      "int $0x30"
      :: "a" (API_REDRAW_WINDOW),
      "b" (w)
      : "cc", "memory"
   );
}

static inline void redraw() {
   redraw_w(get_main_window());
}

static inline void redraw_region(int x, int y, int width, int height, handle_t window) {
   asm volatile(
      "int $0x30"
      :: "a" (API_REDRAW_REGION),
      "b" ((uint32_t)x),
      "c" ((uint32_t)y),
      "d" ((uint32_t)width),
      "S" ((uint32_t)height),
      "D" ((uint32_t)window)
      : "cc", "memory"
   );
}

// exit syscall
static inline __attribute__((noreturn)) void _exit(int status) {
   asm volatile(
      "int $0x30"
      :: "a" (API_END_TASK),
      "b" (status)
      : "cc", "memory"
   );
   __builtin_unreachable();
}

extern void fclose_all(void) __attribute__((weak));

static inline __attribute__((noreturn)) void exit(int status) {
   if(fclose_all) // if linked with stdio
      fclose_all();
   _exit(status);
}

static inline void end_subroutine() {
   asm volatile(
      "int $0x30"
      :: "a" (API_END_SUBROUTINE)
      : "cc", "memory"
   );
}

static inline uint32_t get_task_event_count() {
   uint32_t event_count;
   asm volatile(
      "int $0x30"
      : "=b" (event_count)
      : "a" (API_GET_TASK_EVENT_COUNT)
      : "cc", "memory"
   );
   return event_count;
}

static inline bool wm_override(wm_action_t action, void *callback, handle_t window) {
   bool success;
   asm volatile(
      "int $0x30"
      : "=b" (success)
      : "a" (API_WM_OVERRIDE),
      "b" (action),
      "c" ((uint32_t)callback),
      "d" (window)
      : "cc", "memory"
   );
   return success;
}

static inline int get_width_w(handle_t window) {
   uint32_t output;

   asm volatile (
      "int $0x30;"
      : "=b" (output)
      : "a" (API_RETURN_WINDOW_WIDTH),
      "b" (window)
      : "cc", "memory"
   );

   return output;
}

static inline int get_width() {
   return get_width_w(get_main_window());
}

static inline int get_height_w(handle_t window) {
   uint32_t output;

   asm volatile (
      "int $0x30"
      : "=b" (output)
      : "a" (API_RETURN_WINDOW_HEIGHT),
      "b" (window)
      : "cc", "memory"
   );

   return output;
}

static inline int get_height() {
   return get_height_w(get_main_window());
}

static inline bool mkdirat(handle_t dir, char *path) {
   int success;
   asm volatile (
      "int $0x30"
      : "=b" (success)
      : "a" (API_MKDIR),
      "b" (dir),
      "c" ((uint32_t)path)
      : "cc", "memory"
   );
   return (bool)success;
}

static inline bool mkdir(char *path) {
   if(!get_root) return false;
   return mkdirat(get_root(), path);
}

static inline bool unlinkat(handle_t dir, char *path) {
   int success;
   asm volatile (
      "int $0x30"
      : "=b" (success)
      : "a" (API_UNLINK),
      "b" (dir),
      "c" ((uint32_t)path)
      : "cc", "memory"
   );
   return (bool)success;
}

static inline bool unlink(char *path) {
   if(!get_root) return false;
   return unlinkat(get_root(), path);
}

static inline bool rmdirat(handle_t fd, char *path) {
   int success;
   asm volatile (
      "int $0x30"
      : "=b" (success)
      : "a" (API_RMDIR),
      "b" (fd),
      "c" ((uint32_t)path)
      : "cc", "memory"
   );
   return (bool)success;
}

static inline bool rmdir(char *path) {
   if(!get_root) return false;
   return rmdirat(get_root(), path);
}

static inline int seek(handle_t fd, int offset, int type) {
   fs_seek_t args = {.offset = offset, .type = type};
   int out;
   if(!hcontrol(fd, FS_CTRL_SEEK, (uint32_t)&args, (uint32_t*)&out))
      return -1;
   return out;
}

static inline void bmp_draw(uint8_t *bmp, int x, int y, int scale, bool white_is_transparent) {
   asm volatile (
      "int $0x30;"
      :: "a" (API_DRAW_BMP),
      "b" ((uint32_t)bmp),
      "c" ((uint32_t)x),
      "d" ((uint32_t)y),
      "S" ((uint32_t)scale),
      "D" ((uint32_t)white_is_transparent)
      : "cc", "memory"
   );
}

static inline void write_strat_w(char *str, int x, int y, int colour, handle_t window) {
   // colour=-1 for window text colour
   asm volatile(
      "int $0x30"
      :: "a" (API_WRITE_STRING_AT),
      "b" ((uint32_t)str),
      "c" ((uint32_t)x),
      "d" ((uint32_t)y),
      "S" ((uint32_t)colour),
      "D" ((uint32_t)window)
      : "cc", "memory"
   );
}

static inline void write_strat(char *str, int x, int y, int colour) {
   write_strat_w(str, x, y, colour, get_main_window());
}

static inline void clear_w(handle_t w) {
   asm volatile(
      "int $0x30"
      :: "a" (API_CLEAR_WINDOW),
      "b" (w)
      : "cc", "memory"
   );
}

static inline void clear() {
   clear_w(get_main_window());
}

typedef struct {
   char filename[FS_MAX_FILENAME];
   int type;
   uint32_t file_size;
   bool hidden;
} fs_dir_entry_t;

// count = max entries to read (0 allowed)
// returns -1 on fail, dir size otherwise
static inline int read_dir_at(handle_t dir, char *path, int count, fs_dir_entry_t *entries) {
   int result;

   asm volatile (
      "int $0x30"
      : "=b" (result)
      : "a" (API_READ_DIR),
      "b" (dir),
      "c" ((uint32_t)path),
      "d" (count),
      "S" ((uint32_t)entries)
      : "cc", "memory"
   );

   return result;
}

static inline int read_dir(char *path, int count, fs_dir_entry_t *entries) {
   if(!get_root) return -1;
   return read_dir_at(get_root(), path, count, entries);
}

static inline void debug_write_str(char *str) {
   asm volatile(
      "int $0x30"
      :: "a" (API_DEBUG_WRITE_STR),
      "b" (str)
      : "cc", "memory"
   );
}

static inline void queue_event(void *callback, int delta, void *msg) {
   asm volatile(
      "int $0x30"
      :: "a" (API_QUEUE_EVENT),
      "b" ((uint32_t)callback),
      "c" ((uint32_t)delta),
      "d" ((uint32_t)msg)
      : "cc", "memory"
   );
}

static inline int launch_task_obj(api_launch_info_t info, handle_t *h) {
   uint32_t pid;
   handle_t out_h;
   asm volatile (
      "int $0x30;"
      : "=b" (pid), "=c" (out_h)
      : "a" (API_LAUNCH_TASK),
      "b" ((uint32_t)&info)
      : "cc", "memory"
   );
   if(h) *h = out_h;
   return pid;
}

static inline handle_t get_process_handle(uint32_t pid) {
   handle_t h;
   asm volatile (
      "int $0x30;"
      : "=b" (h)
      : "a" (API_GET_PROCESS_HANDLE),
      "b" (pid)
      : "cc", "memory"
   );
   return h;
}

static inline bool set_setting(api_setting_t setting, uint32_t value) {
   int out;
   asm volatile (
      "int $0x30;"
      : "=b" (out)
      : "a" (API_SET_SETTING),
      "b" ((uint32_t)setting),
      "c" ((uint32_t)value)
      : "cc", "memory"
   );
   return out == 0;
}

// for reading strings, out buffer must be >=256 bytes
static inline uint32_t get_setting(api_setting_t setting, char *out) {
   uint32_t value;
   asm volatile (
      "int $0x30;"
      : "=b" (value)
      : "a" (API_GET_SETTING),
      "b" ((uint32_t)setting),
      "c" ((uint32_t)out)
      : "cc", "memory"
   );
   return value;
}

static inline bool set_window_setting(int setting, uint32_t value, handle_t window) {
   int out;
   asm volatile (
      "int $0x30;"
      : "=b" (out)
      : "a" (API_SET_WINDOW_SETTING),
      "b" ((uint32_t)setting),
      "c" ((uint32_t)value),
      "d" ((uint32_t)window)
      : "cc", "memory"
   );
   return out == 0;
}

static inline uint32_t get_window_setting(int setting, handle_t window) {
   uint32_t value;
   asm volatile (
      "int $0x30;"
      : "=b" (value)
      : "a" (API_GET_WINDOW_SETTING),
      "b" ((uint32_t)setting),
      "c" ((uint32_t)window)
      : "cc", "memory"
   );
   return value;
}

static inline void set_window_title_w(handle_t window, char *title) {
   asm volatile (
      "int $0x30;"
      :: "a" (API_SET_WINDOW_TITLE),
      "b" ((uint32_t)title),
      "c" ((uint32_t)window)
      : "cc", "memory"
   );
}

static inline void set_window_title(char *title) {
   set_window_title_w(get_main_window(), title);
}

static inline handle_t openat(handle_t dir, char *path, uint32_t rights, uint32_t flags) {
   handle_t fd;
   asm volatile (
      "int $0x30"
      : "=b" (fd)
      : "a" (API_OPEN),
      "b" (dir),
      "c" ((uint32_t)path),
      "d" (rights),
      "S" (flags)
      : "cc", "memory"
   );
   return fd;
}

static inline handle_t open(char *path, uint32_t rights, uint32_t flags) {
   if(!get_root) return -1;
   return openat(get_root(), path, rights, flags);
}

static inline int fsize(handle_t fd) {
   int out;
   if(!hcontrol(fd, FS_CTRL_SIZE, 0, (uint32_t*)&out))
      return -1;
   return out;
}

static inline int ftruncate(handle_t fd, int size) {
   return hcontrol(fd, FS_CTRL_TRUNCATE, size, NULL) ? 0 : -1;
}

static inline int read(handle_t fd, char *buf, size_t count) {
   int c;
   asm volatile (
      "int $0x30"
      : "=b" (c)
      : "a" (API_READ),
      "b" ((uint32_t)fd),
      "c" ((uint32_t)buf),
      "d" ((uint32_t)count)
      : "cc", "memory"
   );
   return c;
}

static inline int write(handle_t fd, char *buf, size_t count) {
   int c;
   asm volatile (
      "int $0x30"
      : "=b" (c)
      : "a" (API_WRITE),
      "b" ((uint32_t)fd),
      "c" ((uint32_t)buf),
      "d" ((uint32_t)count)
      : "cc", "memory"
   );
   return c;
}

static inline int close(handle_t fd) {
   int r;
   asm volatile(
      "int $0x30"
      : "=b" (r)
      : "a" (API_CLOSE),
      "b" (fd)
      : "cc", "memory"
   );
   return r;
}

static inline bool renameat(handle_t dir, char *path, char *newname) {
   int success;
   asm volatile (
      "int $0x30"
      : "=b" (success)
      : "a" (API_RENAME),
      "b" (dir),
      "c" ((uint32_t)path),
      "d" ((uint32_t)newname)
      : "cc", "memory"
   );
   return (bool)success;
}

static inline bool rename(char *path, char *newname) {
   if(!get_root) return false;
   return renameat(get_root(), path, newname);
}

static inline uint32_t launch_task(char *path, int argc, char **args, bool copy, bool paused, handle_t *h) {
   if(!get_root) return -1;
   handle_t file_h = open(path, FS_RIGHTS_R, 0);
   if(file_h < 0) return -1;
   uint32_t flags =  (paused ? LAUNCH_PAUSED : 0) | (h ? LAUNCH_HANDLE : 0) | (copy ? LAUNCH_NO_WINDOW : 0);
   msg_handle_t root_msg = {.handle = get_root(), .rights = KOBJ_RIGHT_SAME, .flags = 0};
   api_launch_info_t info = {.h = file_h, .argc = argc, .args = args, .flags = flags, .handle_count = 0, .stdio_handles = STDIO_ALL_DEFAULT, .root = root_msg};
   for(int i = 0; copy && i < 3; i++)
      info.stdio_handles[i] = STDIO_INHERIT;
   uint32_t pid = launch_task_obj(info, h);
   close(file_h);
   return pid;
}

static inline void *vm_alloc(uint32_t size, bool reserve) {
   uint32_t addr;

   asm volatile (
      "int $0x30"
      : "=b" (addr)
      : "a" (API_VM_ALLOC),
      "b" (size),
      "c" (reserve)
      : "cc", "memory"
   );

   return (void*)addr;
}

static inline void *sbrk(uint32_t increment) {
   uint32_t addr;

   asm volatile (
      "int $0x30"
      : "=b" (addr)
      : "a" (API_SBRK),
      "b" ((uint32_t)increment)
      : "cc", "memory"
   );

   return (void*)addr;
}

static inline void create_scrollbar(void (*callback)(int deltaY, int offsetY, int window), handle_t window) {
   asm volatile (
      "int $0x30"
      :: "a" (API_CREATE_SCROLLBAR),
      "b" ((uint32_t)callback),
      "c" ((uint32_t)window)
      : "cc", "memory"
   );
}

static inline uint32_t set_content_height(uint32_t height, handle_t window) {
   uint32_t width;
   asm volatile (
      "int $0x30"
      : "=b" (width)
      : "a" (API_SET_SCROLLABLE_HEIGHT),
      "b" (height),
      "c" (window)
      : "cc", "memory"
   );

   return width;
}

static inline void scroll_to(uint32_t y, handle_t window) {
   asm volatile (
      "int $0x30"
      :: "a" (API_SCROLL_TO),
      "b" (y),
      "c" (window)
      : "cc", "memory"
   );
}

static inline void set_window_size(int width, int height, handle_t w) {
   asm volatile (
      "int $0x30"
      :: "a" (API_SET_WINDOW_SIZE),
      "b" (width),
      "c" (height),
      "d" (w)
      : "cc", "memory"
   );
}

static inline bool focus_process(uint32_t pid) {
   bool success;
   asm volatile (
      "int $0x30"
      : "=b" (success)
      : "a" (API_FOCUS_PROCESS),
      "b" (pid)
      : "cc", "memory"
   );
   return success;
}

static inline void set_window_position(int x, int y, handle_t window) {
   asm volatile (
      "int $0x30"
      :: "a" (API_SET_WINDOW_POSITION),
      "b" (x),
      "c" (y),
      "d" (window)
      : "cc", "memory"
   );
}

typedef struct coord_t {
   int x;
   int y;
} coord_t;

static inline coord_t get_window_position(handle_t window) {
   uint32_t x;
   uint32_t y;
   asm volatile (
      "int $0x30"
      : "=b" (x),
      "=c" (y)
      : "a" (API_GET_WINDOW_POSITION),
      "b" (window)
      : "cc", "memory"
   );
   coord_t coord = {x,y};
   return coord;
}

static inline void set_window_minimised(bool minimised, handle_t window) {
   asm volatile (
      "int $0x30"
      :: "a" (API_SET_WINDOW_MINIMISED),
      "b" (minimised),
      "c" (window)
      : "cc", "memory"
   );
}

typedef struct font_info_t {
   int width;
   int height;
   int padding;
} font_info_t;

static inline font_info_t get_font_info() {
   font_info_t info;
      asm volatile (
      "int $0x30"
      : "=b" (info.width), "=c" (info.height), "=d" (info.padding)
      : "a" (API_GET_FONT_INFO)
      : "cc", "memory"
   );
   return info;
}

static inline handle_t create_window(int width, int height) {
   handle_t h;
      asm volatile (
      "int $0x30"
      : "=b" (h)
      : "a" (API_CREATE_WINDOW),
      "b" (width),
      "c" (height)
      : "cc", "memory"
   );
   return h;
}

static inline bool close_window(handle_t index) {
   int success;
   asm volatile (
      "int $0x30"
      : "=b" (success)
      : "a" (API_CLOSE_WINDOW),
      "b" (index)
      : "cc", "memory"
   );
   return (bool)success;
}

static inline uint32_t create_thread(void (*func)()) {
   uint32_t uid; // task uid
   asm volatile(
      "int $0x30"
      : "=b" (uid)
      : "a" (API_CREATE_THREAD),
      "b" ((uint32_t)func)
      : "cc", "memory"
   );
   return uid;
}

static inline int get_tasks(api_task_t *tasks, int count) {
   int size;
   asm volatile (
      "int $0x30;"
      : "=b" (size)
      : "a" (API_GET_TASKS),
      "b" ((uint32_t)tasks),
      "c" (count)
      : "cc", "memory"
   );
   return size;
}

static inline void sleep(uint32_t ms) {
   asm volatile(
      "int $0x30"
      :: "a" (API_SLEEP),
      "b" (ms)
      : "cc", "memory"
   );
}

static inline uint32_t get_tick() {
   uint32_t ms;
   asm volatile(
      "int $0x30"
      : "=b" (ms)
      : "a" (API_GET_TIMER_TICK)
   );
   return ms;
}

static inline bool pipe(int *readfd, int *writefd) {
   bool success;
   int rfd, wfd;
   asm volatile(
      "int $0x30"
      : "=b" (success),
      "=c" (rfd),
      "=d" (wfd)
      : "a" (API_PIPE)
      : "cc", "memory"
   );
   *readfd = rfd;
   *writefd = wfd;
   return success;
}

static inline handle_t hdup(handle_t h, uint32_t rights) {
   handle_t out;
   asm volatile(
      "int $0x30"
      : "=b" (out)
      : "a" (API_DUP_HANDLE), "b" (h), "c" (rights)
      : "cc", "memory"
   );
   return out;
}

static inline int dup(int fd) {
   return hdup(fd, KOBJ_RIGHT_SAME);
}

static inline bool hinfo(handle_t h, kobj_type_t *type, uint32_t *rights) {
   int t;
   uint32_t r;
   asm volatile(
      "int $0x30"
      : "=b" (t), "=c" (r)
      : "a" (API_HANDLE_INFO), "b" (h)
      : "cc", "memory"
   );
   if(t < 0)
      return false;
   *type = t;
   *rights = r;
   return true;
}

static inline uint32_t get_time() {
   uint32_t time;
   asm volatile(
      "int $0x30"
      : "=b" (time)
      : "a" (API_GET_TIME)
      : "cc", "memory"
   );
   return time;
}

typedef struct date_t {
   uint8_t day;
   uint8_t month;
   uint8_t year;
   uint8_t weekday;
} date_t;

static inline date_t get_date() {
   date_t d;
   asm volatile(
      "int $0x30"
      : "=b" (d.day),
      "=c" (d.month),
      "=d" (d.year),
      "=S" (d.weekday)
      : "a" (API_GET_DATE)
      : "cc", "memory"
   );
   return d;
}

static inline int futex_wait(void *addr, uint32_t expected) {
   int result;
   asm volatile(
      "int $0x30"
      : "=b" (result)
      : "a" (API_FUTEX_WAIT),
      "b" ((uint32_t)addr),
      "c" (expected)
      : "cc", "memory"
   );
   return result;
}

static inline void futex_wake(void *addr) {
   asm volatile(
      "int $0x30"
      :: "a" (API_FUTEX_WAKE),
      "b" ((uint32_t)addr)
      : "cc", "memory"
   );
}

static inline handle_t shared_create(int size) {
   handle_t h;
   asm volatile(
      "int $0x30"
      : "=b" (h)
      : "a" (API_SHARED_CREATE),
      "b" ((uint32_t)size)
      : "cc", "memory"
   );
   return h;
}

static inline void *map(handle_t handle, int index) {
   uint32_t addr;
   asm volatile(
      "int $0x30"
      : "=b" (addr)
      : "a" (API_MAP),
      "b" ((uint32_t)handle),
      "c" (index)
      : "cc", "memory"
   );
   return (void*)addr;
}

static inline bool unmap(uint32_t addr) {
   bool success;
   asm volatile(
      "int $0x30"
      : "=b" (success)
      : "a" (API_UNMAP),
      "b" (addr)
      : "cc", "memory"
   );
   return success;
}

static inline handle_t pci_connect(uint16_t vendor, uint16_t device_id) {
   int h;
   asm volatile(
      "int $0x30"
      : "=b" (h)
      : "a" (API_PCI_CONNECT),
      "b" ((uint32_t)vendor),
      "c" ((uint32_t)device_id)
      : "cc", "memory"
   );
   return h;
}

static inline bool pci_exists(uint16_t vendor, uint16_t device_id) {
   bool exists;
   asm volatile(
      "int $0x30"
      : "=b" (exists)
      : "a" (API_PCI_EXISTS),
      "b" ((uint32_t)vendor),
      "c" ((uint32_t)device_id)
      : "cc", "memory"
   );
   return exists;
}

static inline handle_t dma(uint32_t size, uint32_t *paddr) {
   handle_t h;
   uint32_t p;

   asm volatile (
      "int $0x30"
      : "=b" (h),
      "=c" (p)
      : "a" (API_DMA),
      "b" (size)
      : "cc", "memory"
   );

   *paddr = p;
   return h;
}

static inline handle_t timer_create(handle_t port_h, int delta, bool repeat) {
   handle_t h;
   asm volatile(
      "int $0x30"
      : "=b" (h)
      : "a" (API_TIMER_CREATE),
      "b" (port_h), "c" (delta), "d" (repeat)
      : "cc", "memory"
   );
   return h;
}

// generic handle release
static inline uint32_t hrelease(handle_t handle) {
   bool success;
   asm volatile (
      "int $0x30;"
      : "=b" (success)
      : "a" (API_CLOSE_HANDLE),
      "b" (handle)
      : "cc", "memory"
   );
   return success;
}

static inline bool escalate() {
   bool success;
   asm volatile(
      "int $0x30"
      : "=b" (success)
      : "a" (API_ESCALATE)
      : "cc", "memory"
   );
   return success;
}

static inline int create_port(char *name, bool client_reserves, handle_t *port_h) {
   int status;
   handle_t port;
   asm volatile(
      "int $0x30"
      : "=b" (status), "=c" (port)
      : "a" (API_CREATE_PORT),
      "b" ((uint32_t)name),
      "c" (client_reserves)
      : "cc", "memory"
   );
   *port_h = port;
   return status;
}

static inline int port_connect(char *name, handle_t *conn_h) {
   int status;
   handle_t channel;
   asm volatile(
      "int $0x30"
      : "=b" (status),
      "=c" (channel)
      : "a" (API_PORT_CONNECT),
      "b" ((uint32_t)name)
      : "cc", "memory"
   );
   *conn_h = channel;
   return status;
}

static inline void override_msg(void (*msg_func)(handle_t conn_h, uint32_t flags)) {
   asm volatile(
      "int $0x30"
      :: "a" (API_OVERRIDE_MSG),
      "b" ((uint32_t)msg_func)
      : "cc", "memory"
   );
}

// wrap handle in msg_handle_t with default rights/flags
#define MSG_HANDLE(h) ((msg_handle_t){ (h), KOBJ_RIGHT_SAME, 0 })

// send msg_t obj (currently doesn't support handles)
static inline int msg_send_obj(handle_t conn_h, msg_send_t *msg, uint32_t flags) {
   int status;
   asm volatile(
      "int $0x30"
      : "=b" (status)
      : "a" (API_MSG_SEND),
      "b" (conn_h),
      "c" ((uint32_t)msg),
      "d" (flags)
      : "cc", "memory"
   );
   return status;
}

static inline int msg_send_flags(handle_t conn_h, void *buffer, int length, uint32_t flags) {
   msg_send_t msg = {.buffer = buffer, .size = length, .handle_count = 0};
   return msg_send_obj(conn_h, &msg, flags);
}

static inline int msg_send(handle_t conn_h, void *buffer, int length) {
   return msg_send_flags(conn_h, buffer, length, 0);
}

// send a request the receiver is expected to reply to. client_reserves reserved a slot in the reply queue
static inline int msg_request(handle_t conn_h, void *buffer, int length) {
   return msg_send_flags(conn_h, buffer, length, MSG_EXPECT_REPLY);
}

// answer MSG_EXPECT_REPLY (frees a reserved slot in senders queue)
static inline int msg_reply(handle_t conn_h, void *buffer, int length) {
   return msg_send_flags(conn_h, buffer, length, MSG_REPLY);
}

static inline int msg_read(handle_t conn_h, void *buffer, int size, uint32_t *channel_flags, uint32_t *msg_flags) {
   int status;
   uint32_t channel_flags_val;
   uint32_t msg_flags_val;
   asm volatile(
      "int $0x30"
      : "=b" (status),
      "=c" (channel_flags_val),
      "=d" (msg_flags_val)
      : "a" (API_MSG_READ),
      "b" (conn_h),
      "c" ((uint32_t)buffer),
      "d" (size)
      : "cc", "memory"
   );
   if(status < 0) {
      channel_flags_val = 0;
      msg_flags_val = 0;
   }
   *channel_flags = channel_flags_val;
   *msg_flags = msg_flags_val;
   return status;
}

static inline int msg_wait_for_read(handle_t conn_h) {
   int status;
   asm volatile(
      "int $0x30"
      : "=b" (status)
      : "a" (API_WAIT_ON_RECEIVE),
      "b" (conn_h)
      : "cc", "memory"
   );
   return status;
}

static inline bool snooze() {
   bool success;
   asm volatile(
      "int $0x30"
      : "=b" (success)
      : "a" (API_SNOOZE)
      : "cc", "memory"
   );
   return success;
}

// updates recv_msg
static inline int msg_sync_send_obj(handle_t conn_h, msg_send_t *send_msg, msg_recv_t *recv_msg) {
   int read_size;
   asm volatile(
      "int $0x30;"
      : "=b" (read_size)
      : "a" (API_MSG_CALL),
      "b" (conn_h),
      "c" ((uint32_t)send_msg),
      "d" ((uint32_t)recv_msg)
      : "cc", "memory"
   );
   return read_size;
}

static inline int msg_sync_send(handle_t conn_h, uint8_t *send_buffer, int send_size, uint8_t *receive_buffer, int receive_size) {
   msg_send_t send_msg = {.buffer = send_buffer, .size = send_size, .handle_count = 0};
   msg_recv_t recv_msg = {.buffer = receive_buffer, .buffer_size = receive_size, .handle_count = 0};
   return msg_sync_send_obj(conn_h, &send_msg, &recv_msg);
}

// updates recv_msg
static inline int msg_sync_receive_obj(handle_t port_h, msg_recv_t *recv_msg) {
   int bytes_read;
   asm volatile(
      "int $0x30;"
      : "=b" (bytes_read)
      : "a" (API_MSG_RECEIVE),
      "b" (port_h),
      "c" ((uint32_t)recv_msg)
      : "cc", "memory"
   );
   return bytes_read;
}

static inline int msg_sync_receive(handle_t port_h, uint8_t *receive_buffer, int receive_size, uint32_t *call_uid, handle_t *conn_h, uint32_t *flags) {
   msg_recv_t recv_msg = {.buffer = receive_buffer, .buffer_size = receive_size, .handle_count = 0};
   int r = msg_sync_receive_obj(port_h, &recv_msg);
   if(r >= 0) {
      *conn_h = recv_msg.conn_h;
      *call_uid = recv_msg.call_uid;
      *flags = recv_msg.flags;
   }
   return r;
}

static inline int msg_sync_reply_obj(handle_t conn_h, uint32_t call_uid, msg_send_t *send_msg) {
   int sent_bytes;
   asm volatile(
      "int $0x30;"
      : "=b" (sent_bytes)
      : "a" (API_MSG_REPLY),
      "b" (conn_h),
      "c" (call_uid),
      "d" ((uint32_t)send_msg)
      : "cc", "memory"
   );
   return sent_bytes;
}

static inline int msg_sync_reply(handle_t conn_h, uint32_t call_uid, uint8_t *send_buffer, int send_size) {
   msg_send_t send_msg = {.buffer = send_buffer, .size = send_size, .handle_count = 0};
   return msg_sync_reply_obj(conn_h, call_uid, &send_msg);
}

#endif
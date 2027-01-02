#ifndef WINMGR
#define WINMGR

#include <stdint.h>
#include <stdbool.h>
#include "window_t.h"
#include "registers_t.h"
#include "tasks.h"
#include "lib/api/wm.h"
#include "debug.h"

typedef struct windowmgr_settings_t {
   uint16_t default_window_bgcolour;
   uint16_t default_window_txtcolour;
   bool desktop_enabled;
   bool desktop_bgimg_enabled;
   char desktop_bgimg[WM_SETTING_STR_LEN]; // path
   uint16_t titlebar_colour;
   int theme; // 0 = classic, 1 = gradient
   uint16_t titlebar_colour2; // used for gradient
   int titlebar_gradientstyle; // 0 = horizontal, 1 = vertical
   char font_path[WM_SETTING_STR_LEN];
} windowmgr_settings_t;

#define MAX_WINDOWS 64

#define TITLEBAR_HEIGHT 17

#define TOOLBAR_ITEM_WIDTH 85
#define TOOLBAR_PADDING 3
#define TOOLBAR_ITEM_HEIGHT 15
#define TOOLBAR_HEIGHT 20

#define MENUBAR_HEIGHT 20
#define MENUBAR_MAX_ITEMS 8
#define MENUBAR_PADDING 12
#define MENUBAR_MAX_MENU_SIZE 8
#define MENUBAR_MENU_WIDTH 100

typedef enum {
   MOUSE_CLICK,
   MOUSE_RIGHTCLICK,
   MOUSE_RELEASE,
   MOUSE_HOVER, // move
   MOUSE_DRAG,
   MOUSE_SCROLL,
   KEY_PRESS,
   KEY_RELEASE,
   TASK_CRASH // event to display 'task crashed' dialog
} wm_event_type_t;

#define SCROLL_UP 1
#define SCROLL_DOWN 0
#define SCROLL_AMOUNT 20

void wm_draw();
void wm_redrawall();
void wm_event(wm_event_type_t type, int x, int y, int relX, int relY, uint16_t c);
void wm_event_thread_wake();
void wm_queue_launch(char *path, char **args, int argc, bool focus, bool minimised);
bool wm_call_subroutine(task_state_t *task, task_event_type_t type, uint32_t addr, uint32_t *args, int argc);
void wm_event_defer_yield(int task);

void menubar_init();

bool cursor_hide_region(int x, int y, int width, int height);
void cursor_show(bool hidden);

void window_draw_content_region(window_t *window, int offsetX, int offsetY, int width, int height, bool do_occlude);
void window_draw_content(window_t *window, bool occlude);
void window_draw_outline(window_t *window, bool occlude);
void windowmgr_redrawall();
void windowmgr_redraw_rect(rect_t clip);
void windowmgr_draw();
void windowmgr_focus_swap(window_t *window);

int windowmgr_add();
int getSelectedWindowIndex();
void setSelectedWindowIndex(int index);
int getWindowCount();
void windowmgr_init();
window_t *getWindow(int index);
window_t *get_window_checked(int index, uint32_t uid);
window_t *getSelectedWindow();
void windowmgr_keypress(int scan_code);
void window_draw(window_t *window, bool occlude);
void toolbar_draw();
void menubar_draw();
bool windowmgr_click(int x, int y);
void windowmgr_rightclick(int x, int y);
void windowmgr_dragged(int x, int y, int relX, int relY);
void desktop_draw();
void desktop_click(int x, int y);
void desktop_init();
void desktop_setbgimg(uint8_t *img, int size);
void windowmgr_mousemove(int x, int y, bool mouse_held);
void windowmgr_scroll(int y, int w);
bool window_resize(registers_t *regs, window_t *window, int width, int height, bool callback);
void window_close(int windowIndex, bool end);
void window_minimise(window_t *window, bool minimise);
int get_window_index_from_pointer(window_t *window);
void window_resetfuncs(window_t *window);
void window_removefuncs(window_t *window);
void window_disable(window_t *window);
windowmgr_settings_t *windowmgr_get_settings();
vm_region_t *window_buffer_region(process_t *process, uint32_t fb_paddr);
void window_unmap_buffer(uint32_t fb_paddr);
int window_find_child_slot(window_t *parent);
void window_add_child(window_t *parent, window_t *window, int index);
void window_remove_child(window_t *window);
process_t *process_from_window(window_t *window);

#endif
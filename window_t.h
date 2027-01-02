#ifndef WINDOW_T_H
#define WINDOW_T_H

#include <stdbool.h>
#include "surface_t.h"
#include "windowobj.h"
#include "memory.h"
#include "kobj.h"

#define TEXT_BUFFER_LENGTH 128
#define CMD_HISTORY_LENGTH 10

#define W_CHILDCOUNT 10

typedef struct window_t {
   uint32_t uid;
   char title[20];
   int x;
   int y;
   int width;
   int height; // includes 17px titlebar (titlebar_height)
   char text_buffer[TEXT_BUFFER_LENGTH];
   char *cmd_history[CMD_HISTORY_LENGTH];
   int cmd_history_pos;
   int text_index;
   int text_x;
   int text_y;
   bool needs_redraw;
   bool active; // selected
   bool minimised;
   bool closed;
	bool dragged;
   int drag_x, drag_y;
   bool resized;
   bool resizable;
   int toolbar_pos; // index in toolbar
   bool disabled;
   bool hovering;
   bool hide_outline;
   uint16_t bgcolour; // default
   uint16_t txtcolour; // default
   paddr_t framebuffer; // physical addr
   uint32_t framebuffer_size; // width*(height-titlebar_height)*sizeof(uint16_t)
   int scrollable_content_height; // excludes titlebar height
   int scrolledY;
   windowobj_t *scrollbar;

   surface_t surface;

   windowobj_t *window_objects[20];
   int window_object_count;

	// function pointers, window is type *window_t
	void (*keypress_func)(uint16_t key, void *window);
	void (*keyrelease_func)(uint16_t key, void *window);
   void (*click_func)(int x, int y);
   void (*drag_func)(int x, int y);
   void (*draw_func)(void *window);
   void (*hover_func)(int x, int y);
   void (*resize_func)(uint32_t fb, uint32_t w, uint32_t h);
   void (*release_func)();
   void (*close_func)(void *window);
   void (*rightclick_func)(int x, int y);
   void (*mouseout_func)();
   void (*checkcmd_func)(void *window); // override terminal behaviour

   int read_task; // task to switch on read
   uint32_t read_task_uid;
   char *read_buffer; // buffer for read_func, used by terminal
   int read_size; // buffer size

   void *state;
   int state_size;
   void (*state_free)(void *window, void *regs);

   kobj_inst_t *inst; // lazy allocated
   process_t *owner;
   uint32_t owner_pid;
   handle_t owner_handle; // stable handle for callbacks

   void *children[W_CHILDCOUNT]; // child windows
   int child_count;
   struct window_t *parent; // parent window, or NULL
} window_t;

#endif
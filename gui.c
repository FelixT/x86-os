#include "gui.h"
#include "window.h"
#include "windowmgr.h"
#include "font.h"
#include "events.h"
#include "lib/string.h"
#include "fpu.h"

extern int videomode;

int gui_mouse_x = 0;
int gui_mouse_y = 0;
int gui_mouse_speed = 10;
int gui_mouse_remainder_x = 0;
int gui_mouse_remainder_y = 0;
bool gui_mouse_wrap = false;

uint16_t gui_bg;

bool mouse_enabled = false;
bool mouse_scrolling_enabled = false;
bool mouse_held = false;
bool mouse_heldright = false;

cursor_t default_cursor = {.outline = 27, .fill = 28};
cursor_t resize_cursor = {.outline = 29, .fill = 30};
cursor_id_t shown_cursor = CURSOR_DEFAULT;
bool gui_cursor_shown = false;

surface_t main_surface; // always main buffer, suface may be swapped during redrawall
surface_t surface;

uint16_t cursor_buffer[MAX_FONT_WIDTH*MAX_FONT_HEIGHT]; // store whats behind cursor so it can be restored
int cursor_oldx = 0;
int cursor_oldy = 0;

uint16_t *draw_buffer;

static inline void set_framebuffer(int index, uint16_t colour) {
   if(index < 0 || index >= surface.pitch*surface.height) {
      //window_writestr("Attempted to write outside framebuffer bounds\n", 0, 0);
   } else {
      ((uint16_t*)surface.buffer)[index] = colour;
   }
}

void gui_drawrect(uint16_t colour, int x, int y, int width, int height) {
   draw_rect(&surface, colour, x, y, width, height);
}

void gui_drawline(uint16_t colour, int x, int y, bool vertical, int length) {
   draw_line(&surface, colour, x, y, vertical, length);
}

void gui_clear(uint16_t colour) {
   gui_drawrect(colour, 0, 0, surface.width, surface.height);
}

void gui_drawcharat(char c, uint16_t colour, int x, int y) {
   draw_char(&surface, c, colour, x, y);
}

void gui_redrawall();
void gui_drawchar(char c, uint16_t colour) {

   if(getSelectedWindowIndex() < 0)
      return;

   window_drawchar(c, colour, getSelectedWindowIndex());

}

void gui_writestr(char *c, uint16_t colour) {
   int i = 0;
   while(c[i] != '\0')
      gui_drawchar(c[i++], colour);
}

void gui_printf(char *format, uint16_t colour, ...) {
   va_list args;
   va_start(args, colour);
   char buffer[256];
   vsnprintf(buffer, 256, format, args);
   gui_writestr(buffer, colour);
   va_end(args);
}

void gui_writestrat(char *c, uint16_t colour, int x, int y) {
   int i = 0;
   while(c[i] != '\0') {
      gui_drawcharat(c[i++], colour, x, y);
      x+=getFont()->width+getFont()->padding;
   }
}

void gui_writenum(int num, uint16_t colour) {
   char out[20];
   inttostr(num, out);
   gui_writestr(out, colour);
}

void gui_writenumat(int num, uint16_t colour, int x, int y) {
   char out[20];
   inttostr(num, out);
   gui_writestrat(out, colour, x, y);
}

extern int *font_letter;

extern void wm_thread_main();
extern void wm_launch_thread_main();
extern void wm_event_thread_main();

void gui_init_thread() {
   // kernel thread to kick off other kernel threads
   LAUNCH_KTHREAD(&wm_thread_main, true);
   LAUNCH_KTHREAD(&wm_launch_thread_main, false);
   LAUNCH_KTHREAD(&wm_event_thread_main, false);
   LAUNCH_KTHREAD(&event_thread_main, false);
   gui_redrawall();

   debug_printf("GUI launch thread completed\n");
   // kthread_exit
}

// final init step - doesn't return (launches straight into idle)
void gui_init_complete() {
   asm volatile("cli"); // disable interrupts
   gui_writestr("Enabling ATA HD\n", COLOUR_ORANGE);
   ata_identify(true, true);
   gui_writestr("Enabling FAT\n", COLOUR_ORANGE);
   if(!fat_setup()) {
      gui_writestr("Failed to init fat\n", COLOUR_RED);
      while(true) {} // hang
   }
   gui_writestr("Enabling paging\n", COLOUR_ORANGE);
   page_init();
   gui_writestr("Enabling desktop\n", COLOUR_ORANGE);
   desktop_init();
   gui_writestr("Set up timer\n", COLOUR_ORANGE);
   timer_set_hz(1000);
   gui_writestr("Enabling mouse\n", COLOUR_ORANGE);
   mouse_enable();

   gettasks()[0].reserved = true; // reserved for idle
   LAUNCH_KTHREAD(&gui_init_thread, false);

   gui_writestr("\nInit complete\n", COLOUR_CYAN);

   getSelectedWindow()->minimised = true;
   getSelectedWindow()->active = false;
   setSelectedWindowIndex(-1);

   fpu_enable();
   tasks_init();
}

void gui_init(void) {
   videomode = 1;

   //gui_bg = COLOUR_CYAN;
   gui_bg = COLOUR_BLACK;

   extern uintptr_t surface_boot;
   memcpy(&surface, (void*)surface_boot, sizeof(surface_t));
   main_surface = surface;

   draw_buffer = (uint16_t*)kmalloc(sizeof(uint16_t) * surface.width * surface.height);
   font_letter = (int*)kmalloc(PAGE_SIZE);

   // reserve framebuffer memory so malloc can't assign it
   memory_reserve(surface.buffer, gui_get_framebuffer_size());
   
   //gui_clear(gui_bg);
   font_init();
   windowmgr_init();

   debug_printf("Launched GUI with %ix%i framebuffer at 0x%h\n", surface.width, surface.height, surface.buffer);
}

void gui_redrawall() { // may yield
   wm_redrawall();
}

void gui_keypress(char scan_code) {
   wm_event(KEY_PRESS, 0, 0, 0, 0, (uint16_t)scan_code);
}

void gui_draw_window(int windowIndex) {
   window_draw(getWindow(windowIndex), true);
}

void mouse_set_sample_rate(uint8_t rate) {
   outb(0x64, 0xD4);
   outb(0x60, 0xF3); // set sample rate command
   inb(0x60);
   outb(0x64, 0xD4);
   outb(0x60, rate);
   inb(0x60);
}

void mouse_enable() {
   // https://wiki.osdev.org/Mouse_Input
   // https://wiki.osdev.org/PS/2_Mouse
   // enable ps2 mouse
   
   if(mouse_enabled) return;

   outb(0x64, 0xA8);

   // enable irq12 interrupt by setting status
   outb(0x64, 0x20);
   unsigned char status = (inb(0x60) | 2);
   outb(0x64, 0x60);
   outb(0x60, status);

   // use default mouse settings
   outb(0x64, 0xD4);
   outb(0x60, 0xF6);
   inb(0x60);

   // enable
   outb(0x64, 0xD4);
   outb(0x60, 0xF4);
   inb(0x60);

   // enable scrolling if supported
   mouse_set_sample_rate(200);
   mouse_set_sample_rate(100);
   mouse_set_sample_rate(80);

   outb(0x64, 0xD4);
   outb(0x60, 0xF2); // get id
   inb(0x60);
   uint8_t id = inb(0x60);
   if(id == 3) {
      mouse_scrolling_enabled = true;
      debug_printf("Mouse with scroll support detected\n");
   } else {
      debug_printf("Mouse without scroll support detected\n");
   }

   //gui_cursor_save_bg();
   mouse_enabled = true;
}

// cursor always draws straight to the screen, even while the wm is compositing into draw_buffer
void gui_cursor_save_bg() {
   if(gui_cursor_shown) return;
   uint16_t *terminal_buffer = (uint16_t*) main_surface.buffer;
   for(int y = gui_mouse_y; y < gui_mouse_y + getFont()->height; y++) {
      for(int x = gui_mouse_x; x < gui_mouse_x + getFont()->width; x++) {
         if(x >= 0 && x < (int)main_surface.width && y >=0 && y < (int)main_surface.height)
            cursor_buffer[(y-gui_mouse_y)*(getFont()->width)+(x-gui_mouse_x)] = terminal_buffer[y*main_surface.pitch+x];
      }
   }

   cursor_oldx = gui_mouse_x;
   cursor_oldy = gui_mouse_y;
}

void gui_cursor_restore_bg() {
   if(!gui_cursor_shown) return;
   uint16_t *terminal_buffer = (uint16_t*) main_surface.buffer;
   for(int y = cursor_oldy; y < cursor_oldy + getFont()->height; y++) {
      for(int x = cursor_oldx; x < cursor_oldx + getFont()->width; x++) {
         if(x >= 0 && x < (int)main_surface.width && y >= 0 && y < (int)main_surface.height)
            terminal_buffer[y*main_surface.pitch+x] = cursor_buffer[(y-cursor_oldy)*(getFont()->width)+(x-cursor_oldx)];
      }
   }
   gui_cursor_shown = false;
}

void gui_draw(void) {
   wm_draw();
}

void gui_cursor_draw() {
   if(!mouse_enabled || gui_cursor_shown) return;
   if(shown_cursor == CURSOR_NONE) return;
   cursor_t *cursor;
   switch(shown_cursor) {
      case CURSOR_DEFAULT:
         cursor = &default_cursor;
         break;
      case CURSOR_RESIZE:
         cursor = &resize_cursor;
         break;
      default:
         return;
   }

   draw_char(&main_surface, cursor->outline, 0, gui_mouse_x, gui_mouse_y);
   draw_char(&main_surface, cursor->fill, COLOUR_WHITE, gui_mouse_x, gui_mouse_y);
   gui_cursor_shown = true;
}

void gui_set_cursor(cursor_id_t c) {
   if(shown_cursor == c) return;
   gui_cursor_restore_bg();
   shown_cursor = c;
   gui_cursor_save_bg();
   gui_cursor_draw();
}

cursor_id_t gui_get_cursor() {
   return shown_cursor;
}

void mouse_update(int *relX, int *relY) {
   // scale
   *relX *= gui_mouse_speed;
   *relX += gui_mouse_remainder_x;
   gui_mouse_remainder_x = *relX%10;
   *relX /= 10;
   *relY *= gui_mouse_speed;
   *relY += gui_mouse_remainder_y;
   gui_mouse_remainder_y = *relY%10;
   *relY /= 10;

   if(*relX == 0 && *relY == 0) return;

   gui_mouse_x += *relX;
   gui_mouse_y -= *relY;

   if(gui_mouse_wrap) {
      // wrap around
      gui_mouse_x = (gui_mouse_x % surface.width + surface.width) % surface.width;
      gui_mouse_y = (gui_mouse_y % surface.height + surface.height) % surface.height;
   } else {
      // clamp
      if(gui_mouse_x < 0) gui_mouse_x = 0;
      if(gui_mouse_y < 0) gui_mouse_y = 0;
      if(gui_mouse_x >= surface.width - 2) gui_mouse_x = surface.width - 3;
      if(gui_mouse_y >= surface.height) gui_mouse_y = surface.height - 1;
   }

   gui_cursor_restore_bg();
   gui_cursor_save_bg();
   gui_cursor_draw();

   // while held, hover is handled by the drag event
   if(!mouse_held)
      wm_event(MOUSE_HOVER, gui_mouse_x, gui_mouse_y, 0, 0, 0);
}

void mouse_leftclick(int relX, int relY) {
   // dragging windows
   if(mouse_held) {
      wm_event(MOUSE_DRAG, gui_mouse_x, gui_mouse_y, relX, relY, 0);
   } else {
      mouse_held = true;
      wm_event(MOUSE_CLICK, gui_mouse_x, gui_mouse_y, 0, 0, 0);
   }
}

void mouse_release() {
   if(mouse_held) {
      wm_event(MOUSE_RELEASE, gui_mouse_x, gui_mouse_y, 0, 0, 0);
      wm_event(MOUSE_HOVER, gui_mouse_x, gui_mouse_y, 0, 0, 0);
   }

   mouse_held = false;
   mouse_heldright = false;
}

void mouse_rightclick() {
   if(mouse_heldright) {
      // nothing
   } else {
      wm_event(MOUSE_RIGHTCLICK, gui_mouse_x, gui_mouse_y, 0, 0, 0);
      mouse_heldright = true;
   }
}

uint16_t *gui_get_framebuffer() {
   return (uint16_t*)surface.buffer;
}

uint32_t gui_get_framebuffer_size() {
   return surface.pitch*surface.height*2; // includes row padding
}

gui_window_t *gui_get_windows() {
   return (void*)getWindow(0);
}

size_t gui_get_width() {
   return surface.width;
}

size_t gui_get_height() {
   return surface.height;
}

surface_t *gui_get_surface() {
   return &surface;
}

uint32_t gui_get_window_framebuffer(int windowIndex) {
   gui_window_t *window = getWindow(windowIndex);
   return (uint32_t)window->framebuffer;
}

void gui_showtimer(int number) {
   gui_drawrect(gui_bg, -10, 5, 7, 11);
   gui_writenumat(number, COLOUR_WHITE, -10, 5);
}
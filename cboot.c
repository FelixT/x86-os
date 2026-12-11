// bootloader 1 loader
// located in memory at 0x7e00 size 63.5k
// init text mode terminal, interrupts, ata
// loads kernel to 0x1000000 (KERNEL_START)
// just go ahead and load the kernel to the 'higher half location'
// which simplies enabling paging (can identity map)

#include "ata.h"
#include "terminal.h"
#include "draw.h"
#include "font.h"
#include "surface_t.h"
#include "memory.h"
#include "com.h"

extern uint8_t videomode;

surface_t surface;

int size = KERNEL_SIZE;

extern uint8_t e820_table[128*20];
extern uint8_t vbe_mode_info_structure[256];

int gui_font_y = 5;

page_dir_entry_t *page_dir = NULL;

void cboot_writestr(char *c) {
   if(videomode) {
      // gui
      draw_string(&surface, c, 0xFFFF, 5, gui_font_y);
      gui_font_y += getFont()->height + getFont()->padding_y;
   } else {
      // cli
      terminal_write(c);
   }
}

void cboot_printf(char *format, ...) {
   char buffer[512];
   va_list args;
   va_start(args, format);
   vsnprintf(buffer, 512, format, args);
   va_end(args);
   cboot_writestr(buffer);
}

void debug_writestr(char *c) {
   cboot_printf("%s", c);
}

void gui_writestr(char *c, uint16_t colour) {
   (void)colour;
   cboot_printf("%s", c);
}

void gui_writenum(int num, uint16_t colour) {
   (void)colour;
   cboot_printf("%i", num);
}

void debug_printf(char *format, ...) {
   char buffer[512];
   va_list args;
   va_start(args, format);
   vsnprintf(buffer, 512, format, args);
   va_end(args);
   cboot_writestr(buffer);
}

void gui_printf(char *format, uint16_t colour, ...) {
   (void)colour;
   char buffer[512];
   va_list args;
   va_start(args, colour);
   vsnprintf(buffer, 512, format, args);
   va_end(args);
   cboot_writestr(buffer);
}

void kernel_yield_if_blocking() {
   // can't yield during boot
}

bool task_interrupt_set(int taskid, bool replace) {
   (void)taskid;
   (void)replace;
   return false;
}

int get_current_task() {
   return -1;
}

void kernel_panic() {
   cboot_writestr("Kernel panic in boot...\n");
   while(true) {
      asm volatile("hlt");
   }
}

void cboot() {
   com_init();
   e820_entry_t *e820_info = (e820_entry_t*)(&e820_table);
   memory_init(e820_info);

   vbe_mode_info_t *vbe_info = (vbe_mode_info_t*)(&vbe_mode_info_structure);
   // setup text
   if(videomode) {
      // gui, setup surface
      surface.buffer = vbe_info->framebuffer;
      surface.width = vbe_info->width;
      surface.height = vbe_info->height;
      if(vbe_info->pitch >= vbe_info->width*(vbe_info->bpp/8)) // sanity check
         surface.pitch = vbe_info->pitch / (vbe_info->bpp/8);
      else
         surface.pitch = vbe_info->width;

      // set black
      uint16_t *fb = (uint16_t*)vbe_info->framebuffer;
      for(int i = 0; i < surface.pitch*surface.height; i++)
         fb[i] = 0;

      font_init();
      cboot_printf("Found framebuffer at 0x%h", surface.buffer);
   } else {
      // cli
      terminal_clear();
   }

   cboot_printf("Loading into 0x%h", KERNEL_START);
   ata_identify(true, true);

   uint8_t *bytes = ata_read_exact(true, true, 64000, size);
   if(!bytes) {
      cboot_printf("FATAL: failed reading kernel from disk");
      while(true) {} // hang
   }
   cboot_printf("Loaded at 0x%h", bytes);
   cboot_printf("Allocated %i/%i", get_allocated_blocks(), get_block_count());

   cboot_printf("Copying to 0x%h", KERNEL_START);
   memcpy_fast((void*)KERNEL_START, bytes, size);

   cboot_printf("Freeing");
   kfree(bytes);

   cboot_printf("Jumping");
   
   // pass parameters to kernel (start_32/cmain)
   if(videomode) {
      asm volatile(
         "movl $1, %%eax\n\t" // videomode = 1
         "movl %0, %%ebx\n\t" // surface ptr
         "movl %1, %%ecx\n\t" // e820_table/memory table ptr
         "jmp *%2\n\t"
         :
         : "r" (&surface), "r" (&e820_table),
         "r" ((void*)KERNEL_START)
         : "%eax", "%ebx", "%ecx"
      );
   } else {
      asm volatile(
         "movl $0, %%eax\n\t" // videomode = 0
         "movl %0, %%ebx\n\t" // surface ptr
         "movl %1, %%ecx\n\t" // e820_table/memory table ptr
         "jmp *%2\n\t"
         :
         : "r" (&surface), "r" (&e820_table),
         "r" ((void*)KERNEL_START)
         : "%eax", "%ebx", "%ecx"
      );
   }

}
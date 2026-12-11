#include <stdint.h>
#include <stddef.h>

extern "C" {
#include "gui.h"
#include "memory.h"
#include "interrupts.h"
#include "tasks.h"
#include "terminal.h"
#include "registers_t.h"
#include "ata.h"
#include "pci.h"
#include "com.h"
#include "paging.h"

extern void gdt_flush();
extern void tss_flush();
}

extern uint32_t e820_table_boot;

void cmain_gui_init() {
   com_init();
   idt_init();
   memory_init((e820_entry_t*)e820_table_boot);
   tss_init();
   tss_df_init(); // handle double faults
   gdt_flush();
   tss_flush();
   gui_init(); // reads from surface_boot - must be before page init
   page_init();
   gui_launch();
   tasks_alloc();
   pci_check_devices();

   register_irq(0, timer_handler);
   register_irq(1, keyboard_handler);
   register_irq(12, mouse_handler);
   register_irq(14, ata_interrupt); // acknowledge
   register_irq(16, software_handler);

   gui_init_complete();
}

void cmain_cli_init() {
   idt_init();
   terminal_clear();
   terminal_prompt();
   tss_init();
   tss_df_init();
   gdt_flush();
   tss_flush();

   register_irq(0, timer_handler);
   register_irq(1, keyboard_handler);
}

extern "C" {

extern uint32_t videomode;
 
void cmain() {
   if(videomode)
      cmain_gui_init();
   else
      cmain_cli_init();

   while(true)
      asm volatile("nop");
}

}
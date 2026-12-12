#ifndef MEMORY_H
#define MEMORY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// assuming a total memory size of >~64mb
// kernel is loaded into KERNEL_START

// physical memory layout
#define KERNEL_SIZE  0x60000 // kernel binary size (> the real size of ~250k)

#define KERNEL_START 0x100000 // loaded to here in bootloader1
#define KERNEL_END   0x160000 // KERNEL_START + KERNEL_SIZE

// kstack used for kernel page dir (before any tasks are launched, each task has its own kstack located in heap)
#define KSTACK_START 0x160000
#define TOS_KERNEL   0x164000 // KSTACK_START + KSTACK_SIZE
#define KSTACK_SIZE  0x004000

#define KSTACK_DF_START 0x164000 // separate kstack for running double fault exception handler
#define KSTACK_DF_TOS   0x168000

// space for allocator data structures (block_bitmap + mem_status)
// contains enough space to track entire 32 bit address space
#define HEAP_ALLOCATOR        0x168000 // block bitmap addr (0x20000 bytes)
#define HEAP_ALLOCATOR_STATUS 0x188000 // mem_status addr (0x100000 bytes)
#define HEAP_ALLOCATOR_END    0x288000

// kernel page tables (shared across all page dirs)
// entire kernel vmem 0xC0000000+ is sizeof(page_table_entry_t)*(0x40000000/0x1000) = 4*0x40000 = 0x100000
// covered by 256 page tables 0x40000000/(0x1000*1024)
#define KERNEL_PAGE_TABLES     0x288000
#define KERNEL_PAGE_TABLES_END 0x388000

// 0x388000 - 0xF00000 (~12mb) unused

#define HEAP_KERNEL 0x1000000 // unified physical heap for user & kernel - runs until end of usable mem
// this is currently identity mapped and limited to addr 0x8000000

// virtual memory layout

#define VM_START 0xA0000000 // where vmem for a process starts
#define VM_END   0xB0000000

#define V_STACKS_START 0xB0000000 // program stack for each mapped to known location (V_STACKS_START+i*TASK_STACK_SIZE)
#define V_SBRK_START   0xB1000000
#define V_SBRK_END     0xB2000000
#define V_HEAP_START   0xB2000000 // range for heap vmem locations for processes
#define V_HEAP_END     0xC0000000

// kernel vm lives at 0xC0000000+

#define V_KERNEL_OFFSET 0 // used as offset for page tables
#define V_KERNEL_START 0xC0000000
#define VM_KERNEL_START 0xC8000000
#define VM_KERNEL_END   0xD8000000

typedef enum {
   MEM_FREE,
   MEM_SLAB,
   MEM_HEAP,
   MEM_HEAPCONT,
   MEM_RESERVE
} mem_type_t;

typedef struct e820_entry_t {
   uint32_t base_addr_low;
   uint32_t base_addr_high;
   uint32_t length_low;
   uint32_t length_high;
   uint32_t type;
} __attribute__((packed)) e820_entry_t;

void memory_reserve(uint32_t offset, int bytes); // reserve memory for kernel
void kfree(void *mem);
void memory_init(e820_entry_t *e820_table);
void *kmalloc(int bytes);
void *kmalloc_type(int bytes, mem_type_t type);
void *page_alloc(int bytes);
void memcpy_fast(void *dest, const void *src, size_t bytes);
int get_allocated_blocks();
int get_block_count();
uint32_t *memory_get_bitmap();
uint8_t *memory_get_status();
bool mem_reserve(int pages); // reserve pages for later allocation
void mem_unreserve(int pages);

#endif
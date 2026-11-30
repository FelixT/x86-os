#ifndef MEMORY_H
#define MEMORY_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// assuming a total memory size of >~64mb
// kernel is loaded into KERNEL_START

// physical memory layout
#define KERNEL_SIZE  0x60000 // kernel binary size (> the real size of ~250k)

#define KERNEL_START 0x1000000 // loaded to here in bootloader1
#define KERNEL_END   0x1060000 // KERNEL_START + KERNEL_SIZE

// kstack used for kernel page dir (before any tasks are launched, each task has its own kstack located in heap)
#define KSTACK_START 0x160000
#define TOS_KERNEL   0x164000 // KSTACK_START + KSTACK_SIZE
#define KSTACK_SIZE  0x04000

#define KSTACK_DF_START 0x164000 // separate kstack for running double fault exception handler
#define KSTACK_DF_TOS 0x168000

#define HEAP_KERNEL     0x1060000 // unified physical heap for user & kernel
#define HEAP_KERNEL_END 0x3060000 // HEAP_KERNEL + 0x2000000

#define KERNEL_HEAP_SIZE 0x2000000 // bytes

// virtual memory layout
// todo: kernel mapped to highest half of memory (0xC0000000-0xFFFFFFFF)
// currently, loaded & identity mapped to known location

// physical -> virtual offset is 0 for now (V_KERNEL_START-KERNEL_START)
#define V_KERNEL_OFFSET 0x0
#define V_KERNEL_START 0x1000000
#define V_KERNEL_END   0x1060000 // V_KERNEL_START + 0x60000 (kernel size 0x60000)

// process vmem for heap is KERNEL_END - VM_START

#define VM_START 0xA0000000 // where vmem for a process starts
#define VM_END 0xC0000000

#define V_STACKS_START 0xC0000000 // program stack for each mapped to known location (V_STACKS_START+i*TASK_STACK_SIZE)
#define V_HEAP_START 0xD0000000
#define V_HEAP_END 0xF0000000

typedef enum {
   MEM_FREE,
   MEM_SLAB,
   MEM_HEAP,
   MEM_HEAPCONT,
   MEM_RESERVE
} mem_type_t;

void memory_reserve(uint32_t offset, int bytes);
void kfree(void *mem);
void memory_init();
void *kmalloc(int bytes);
void *kmalloc_type(int bytes, mem_type_t type);
void *page_alloc(int bytes);
void *resize(uint32_t offset, int oldsize, int newsize);
void memcpy_fast(void *dest, const void *src, size_t bytes);
int allocated_blocks();
uint32_t *memory_get_bitmap();
bool mem_reserve(int pages);
void mem_unreserve(int pages);

#endif
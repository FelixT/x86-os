#ifndef VMEM_H
#define VMEM_H

#include <stdint.h>
#include "kobj.h"
#include "paging.h"

#define VM_FLAG_WRITE 1
#define VM_FLAG_NO_CACHE 2

typedef enum {
   VM_KOBJ,
   VM_HEAP,
   VM_SBRK, // legacy heap
   VM_STACK, // mem reserved for user stack
   VM_PROG,
   VM_FRAMEBUFFER, // wm owned buffer shared between kernel and user
   VM_WINDOW, // window framebuffer mapped to user (todo: kobj)
   VM_CHECKCMD,
   VM_KMEM, // physical memory mapped into kernel mem
   VM_RESERVED // reserved for kernel
} vm_region_type_t;

typedef struct vm_region_range_t {
   uint32_t start;
   uint32_t end;
} vm_region_range_t;

typedef struct vm_region_t {
   uint32_t vaddr;
   vm_region_type_t type;
   kobj_inst_t *inst; // inst the mapping belongs to (VM_KOBJ)
   uint32_t size;
   uint32_t flags;
   int reserved; // pages counted in alloc_pages (mem_reserve) but not yet faulted in
   struct vm_region_t *next; // sorted by vaddr
} vm_region_t;

typedef struct vm_space_t {
   vm_region_t *regions; // linked list sorted by vaddr
   uint32_t start, end; // range of allowed vaddrs
   page_dir_entry_t *dir;
   bool user;
   uint32_t no_allocated;
} vm_space_t;

void vm_init();
vm_region_t *vm_find(vm_space_t *space, uint32_t vaddr);
void vm_free(vm_space_t *space, vm_region_t *region);
vm_region_t *vm_alloc(vm_space_t *space, vm_region_type_t type, uint32_t start, uint32_t end, uint32_t size, uint32_t flags, kobj_inst_t *inst);
vm_region_t *vm_alloc_at(vm_space_t *space, vm_region_type_t type, uint32_t vaddr, uint32_t size, uint32_t flags, kobj_inst_t *inst);
bool vm_unmap(vm_space_t *space, uint32_t vaddr);
void vm_space_free(vm_space_t *space);
vm_space_t *vm_get_kernel_space();
vm_region_t *vm_kalloc(vm_region_type_t type, uint32_t size, uint32_t flags, kobj_inst_t *inst);
bool vm_kfree(uint32_t vaddr);
vm_region_t *vm_kalloc_at(vm_region_type_t type, uint32_t vaddr, uint32_t size, uint32_t flags, kobj_inst_t *inst);
vm_region_t *vm_kfind(uint32_t vaddr);

#endif

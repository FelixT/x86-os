#include "vmem.h"
#include "memory.h"
#include <stddef.h>

static vm_space_t kernel_space = { .dir = NULL, .user = false, .regions = NULL, .start = V_KERNEL_START, .end = VM_KERNEL_END, .no_allocated = 0 };

void vm_init() {
   kernel_space.dir = page_get_kernel_pagedir();
}

vm_region_t *vm_alloc(vm_space_t *space, vm_region_type_t type, uint32_t start, uint32_t end, uint32_t size, uint32_t flags, kobj_inst_t *inst) {
   if(!size) return NULL;
   if(start < space->start || end > space->end || start >= end) return NULL;
   size = page_align_up(size);

   uint32_t vmem = start;
   vm_region_t *region = space->regions;
   vm_region_t *prev = NULL;
   while(region) {
      if(region->vaddr >= vmem && region->vaddr - vmem >= size)
         break; // found gap at vmem
      if(region->vaddr + region->size > vmem)
         vmem = region->vaddr + region->size;
      prev = region;
      region = region->next;
   }

   uint32_t vmem_end = vmem + size;
   if(vmem_end < start || vmem_end > end) // outside vmem range
      return NULL;
   
   vm_region_t *new = kmalloc(sizeof(vm_region_t));
   if(!new)
      return NULL;
   new->type = type;
   new->flags = flags;
   new->vaddr = vmem;
   new->size = size;
   new->inst = inst;
   new->reserved = 0;
   new->next = region;
   if(inst)
      kobj_add_ref(inst); // mapping holds a ref count even if handle is closed
   if(prev) {
      prev->next = new;
   } else {
      space->regions = new;
   }
   return new;
}

vm_region_t *vm_alloc_at(vm_space_t *space, vm_region_type_t type, uint32_t vaddr, uint32_t size, uint32_t flags, kobj_inst_t *inst) {
   if(size == 0 || (vaddr & PAGE_MASK)) // must be page aligned
      return NULL;
   size = page_align_up(size);
   if(size == 0 || vaddr + size < vaddr) // overflow
      return NULL;
   uint32_t end = vaddr + size;
   if(vaddr < space->start || end > space->end) return NULL;

   vm_region_t *region = space->regions;
   vm_region_t *prev = NULL;
   while(region && region->vaddr < end) {
      if(region->vaddr + region->size > vaddr)
         return NULL; // overlaps
      prev = region;
      region = region->next;
   }

   vm_region_t *new = kmalloc(sizeof(vm_region_t));
   if(!new)
      return NULL;
   new->type = type;
   new->flags = flags;
   new->vaddr = vaddr;
   new->size = size;
   new->next = region;
   new->inst = inst;
   new->reserved = 0;
   if(inst)
      kobj_add_ref(inst); // mapping holds a ref count even if handle is closed
   if(prev) {
      prev->next = new;
   } else {
      space->regions = new;
   }

   return new;
}

// find which vm region addr is in
vm_region_t *vm_find(vm_space_t *space, uint32_t vaddr) {
   vm_region_t *region = space->regions;
   while(region) {
      if(vaddr >= region->vaddr && vaddr - region->vaddr < region->size)
         return region;
      region = region->next;
   }
   return NULL;
}

// cleanup
void vm_free(vm_space_t *space, vm_region_t *region) {
   if(region->reserved > 0)
      mem_unreserve(region->reserved);
   if(region->inst)
      kobj_release_ref(region->inst);
   if(region->type == VM_PROG || region->type == VM_HEAP || region->type == VM_SBRK || region->type == VM_CHECKCMD) {
      for(uint32_t i = 0; i < region->size; i += PAGE_SIZE) {
         uint32_t v_addr = region->vaddr + i;
         int r = page_checkmapping(space->dir, v_addr);
         if((space->user && (r == PAGE_USERRW || r == PAGE_USERREAD)) || (!space->user && r != PAGE_NOTPRESENT)) {
            // allocated page, free the physical memory
            uint32_t paddr = page_getphysical(space->dir, v_addr);
            if(paddr)
               kfree((void*)paddr);
         }
      }
   }
   kfree(region);
}

bool vm_unmap(vm_space_t *space, uint32_t vaddr) {
   vm_region_t *prev = NULL;
   vm_region_t *region = space->regions;
   while(region) {
      if(vaddr >= region->vaddr && vaddr - region->vaddr < region->size) {
         // found
         if(prev)
            prev->next = region->next;
         else
            space->regions = region->next;

         vm_region_type_t r_type = region->type;
         uint32_t r_vaddr = region->vaddr;
         uint32_t r_size = region->size;
         vm_free(space, region);
         int sz = unmap_size(space->dir, r_vaddr, r_size);
         if(r_type == VM_KOBJ)
            space->no_allocated -= sz;
         return true;
      }
      prev = region;
      region = region->next;
   }
   return false;
}

// free all vm in space
void vm_space_free(vm_space_t *space) {
   vm_region_t *region = space->regions;
   while(region) {
      vm_region_t *next = region->next;
      vm_free(space, region);
      region = next;
   }

   space->regions = NULL;
}

vm_space_t *vm_get_kernel_space() {
   return &kernel_space;
}

vm_region_t *vm_kalloc(vm_region_type_t type, uint32_t size, uint32_t flags, kobj_inst_t *inst) {
   return vm_alloc(&kernel_space, type, VM_KERNEL_START, VM_KERNEL_END, size, flags, inst);
}

vm_region_t *vm_kalloc_at(vm_region_type_t type, uint32_t vaddr, uint32_t size, uint32_t flags, kobj_inst_t *inst) {
   return vm_alloc_at(&kernel_space, type, vaddr, size, flags, inst);
}

bool vm_kfree(uint32_t vaddr) {
   return vm_unmap(&kernel_space, vaddr);
}

vm_region_t *vm_kfind(uint32_t vaddr) {
   return vm_find(&kernel_space, vaddr);
}

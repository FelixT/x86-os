// elf32
// https://refspecs.linuxbase.org/elf/gabi4+/ch5.pheader.html

#include "elf.h"
#include "paging.h"
#include "debug.h"
#include "memory.h"
#include "tasks.h"
#include "memory.h"
#include "lib/maths.h"

#define ELF_FLAG_X 1
#define ELF_FLAG_W 2
#define ELF_FLAG_R 4

// load and create task for elf binary
static int elf_load(uint8_t *prog, uint32_t size) {
   elf_header_t *elf_header = (elf_header_t*)prog;
   // fail if
   // elf_header->type != 2 i.e. not exec
   // elf_header->prog_header_entry_count == 0
   // elf signature invalid
   if(elf_header->type != 2) {
      debug_printf("\nELF Type %u is not supported\n", elf_header->type);
      return -1;
   }
   if(elf_header->prog_header_entry_count == 0) {
      debug_printf("\nELF has 0 entry headers\n");
      return -1;
   }
   uint32_t headers_size = elf_header->prog_header_entry_count * sizeof(elf_prog_header_t);
   if(elf_header->prog_header > size || headers_size > size - elf_header->prog_header) {
      debug_printf("Invalid ELF size\n");
      return -1;
   }
   if(memcmp(elf_header->magic, "\x7F""ELF", 4) != 0) {
      debug_printf("Invalid ELF signature\n");
      return -1;
   }

   // create task
   int task_index = get_free_task_index();
   if(task_index == -1) {
      debug_printf("No free tasks\n");
      return -1;
   }

   if(create_task_entry(task_index, elf_header->entry, 0, false, NULL) == -1) {
      debug_printf("elf_load: create task entry failed\n");
      task_unreserve(task_index);
      return -1;
   }

   task_state_t *task = &gettasks()[task_index];

   // create page directory
   page_dir_entry_t *dir = new_page(task->process);
   if(!dir) {
      debug_printf("elf_load: failed to create page dir\n");
      task_discard_entry(task_index);
      return -1;
   }
   task->process->page_dir = dir;
   task->process->vm_space.dir = dir;

   elf_prog_header_t *headers = (elf_prog_header_t*)(prog + elf_header->prog_header);

   bool found = false; // found a valid loadable segment
   uint32_t start = 0xFFFFFFFF;
   uint32_t end = 0;

   for(int i = 0; i < elf_header->prog_header_entry_count; i++) {
      elf_prog_header_t *ph = &headers[i];
      if(ph->segment_type != 1) // Only LOAD segments
         continue;

      if(!ph->flags)
         continue; // no permissions, ignore

      if(ph->p_offset + ph->p_filesz > size) {
         debug_printf("ELF segment %u exceeds binary size\n", i);
         task_abort_setup(task_index);
         return -1;
      }

      found = true;

      uint32_t v_start = page_align_down(ph->p_vaddr);
      uint32_t v_end = page_align_up(ph->p_vaddr + ph->p_memsz);
      if(v_start < start) start = v_start;
      if(v_end > end) end = v_end;

      uint32_t v_flags = 0;
      if(ph->flags & ELF_FLAG_W) v_flags |= VM_FLAG_WRITE;

      // create vm region for pages in the segment that haven't been previously allocated
      uint32_t r_start = v_start;
      for(uint32_t v_addr = v_start; v_addr < v_end; v_addr += PAGE_SIZE) {
         vm_region_t *region = process_find_vm(task->process, v_addr);
         if(region && region->type != VM_PROG) {
            debug_printf("elf_load: segment conflicts with memory at 0x%h type %i\n", v_addr, region->type);
            task_abort_setup(task_index);
            return -1;
         }
         if(!region) break; // segments are ordered
         region->flags |= v_flags;
         r_start += PAGE_SIZE;
      }
      
      if(r_start < v_end) {
         vm_region_t *region = process_alloc_vm_at(task->process, VM_PROG, r_start, v_end - r_start, v_flags, NULL);
         if(!region) {
            debug_printf("elf_load: failed to allocate vm region for segment %u\n", i);
            task_abort_setup(task_index);
            return -1;
         }
      }

      // write each page
      for(uint32_t v_addr = v_start; v_addr < v_end; v_addr += PAGE_SIZE) {
         int status = page_checkmapping(dir, v_addr); // check if already mapped
         paddr_t p_mem;
         if(status == PAGE_USERRW || status == PAGE_USERREAD) {
            p_mem = page_getphysical(dir, v_addr);
            if(v_flags & VM_FLAG_WRITE && status != PAGE_USERRW) {
               if(!map(dir, (uint32_t)p_mem, v_addr, 1, 1, 0)) {
                  debug_printf("elf_load: failed to remap page 0x%h rw\n", v_addr);
                  task_abort_setup(task_index);
                  return -1;
               }
            }
         } else if(status == PAGE_NOTPRESENT) {
            p_mem = page_alloc(PAGE_SIZE);
            if(!p_mem) {
               debug_printf("elf_load: failed to allocate page\n");
               task_abort_setup(task_index);
               return -1;
            }
            memset(kmem_virt(p_mem), 0, PAGE_SIZE);
            if(!map(dir, (uint32_t)p_mem, v_addr, 1, (v_flags & VM_FLAG_WRITE)>0, 0)) {
               debug_printf("elf_load: failed to map page 0x%h\n", v_addr);
               kfree(kmem_virt(p_mem));
               task_abort_setup(task_index);
               return -1;
            }
         } else {
            debug_printf("elf_load: page 0x%h belongs to kernel\n", v_addr);
            task_abort_setup(task_index);
            return -1;
         }

         // write into p_mem
         uint32_t lo = max(v_addr, ph->p_vaddr);
         uint32_t hi = min(v_addr + PAGE_SIZE, ph->p_vaddr + ph->p_filesz);
         if(hi > lo)
            memcpy_fast((uint8_t*)kmem_virt(p_mem) + (lo - v_addr), prog + ph->p_offset + (lo - ph->p_vaddr), hi - lo);
      }
   }

   if(!found) {
      debug_printf("ELF has no valid LOAD segments\n");
      task_abort_setup(task_index);
      return -1;
   }

   uint32_t heap_start = end; // todo: vm regions
   if(heap_start < V_SBRK_START)
      heap_start = V_SBRK_START;

   task->process->vmem_start = start;
   task->process->vmem_end = end;
   task->process->prog_size = size;
   task->process->heap_start = heap_start;
   task->process->heap_end = heap_start;

   return task_index;
}

// doesn't switch to new task. task is not enabled
int elf_setup(uint8_t *prog, uint32_t size) {
   int task_index = elf_load(prog, size);
   if(task_index < 0) return -1;

   if(!setup_task_init(task_index)) {
      debug_printf("elf_setup: task setup failed\n");
      task_discard_entry(task_index);
      return -1;
   }

   return task_index;
}

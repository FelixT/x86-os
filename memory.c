// https://wiki.osdev.org/Memory_Map_(x86)

#include "memory.h"
#include "gui.h"
#include "kalloc.h"
#include "com.h"
#include "lib/string.h"
#include "lib/maths.h"

// page/'block' allocator

static int head = 0; // block num of first free entry
static int alloc_pages = 0; // includes reserved

static int block_count;
static uint32_t *block_bitmap = (uint32_t*)HEAP_ALLOCATOR; // array length block_count/32
static uint8_t *mem_status = (uint8_t*)(HEAP_ALLOCATOR_STATUS); // array length block_count

static kcache_t mem16_cache; // 16 bytes
static kcache_t mem32_cache;
static kcache_t mem64_cache;
static kcache_t mem128_cache;
static kcache_t mem256_cache;
static kcache_t mem512_cache;

bool mem_high_half = false; // whether kmalloc/kheap_virtual should return kvmem pointers or physical pointers

static void memory_unreserve(uint32_t offset, int bytes);

void memory_init(e820_entry_t *e820_table) {
   // setup caches
   kalloc_init(&mem16_cache, 4, 16);
   kalloc_init(&mem32_cache, 4, 32);
   kalloc_init(&mem64_cache, 4, 64);
   kalloc_init(&mem128_cache, 4, 128);
   kalloc_init(&mem256_cache, 4, 256);
   kalloc_init(&mem512_cache, 16, 512); // 16 aligned for fpu buffer

   uint32_t usable_end = HEAP_KERNEL;

   // check mem
   char buf[512];
   for(int i = 0; i < 128; i++) {
      e820_entry_t *entry = &e820_table[i];
      if(entry->type == 0) break; // end of table
      sprintf(buf, "e820 entry %i: 0x%h-0x%h, type %i\n", i, entry->base_addr_low, entry->base_addr_low+entry->length_low, entry->type);
      com_write(buf);
      if(entry->base_addr_high != 0 || entry->length_high != 0) continue; // skip 64bit mem
      uint32_t start = entry->base_addr_low;
      uint32_t end = start + entry->length_low;
      if(end != 0 && end < HEAP_KERNEL) continue;
      if(entry->type != 0x1) continue;
      usable_end = max(usable_end, end);
   }

   // heap is identity mapped, so limit to 128mb to avoid conflict with default elf load addr
   usable_end = min(usable_end, 0x8000000);

   block_count = (usable_end - HEAP_KERNEL)/PAGE_SIZE;
   sprintf(buf, "Usable size: 0x%h / Block count: %i\n", usable_end - HEAP_KERNEL, block_count);
   com_write(buf);

   // set all to allocated
   alloc_pages = block_count;
   memset(block_bitmap, 0xFF, sizeof(uint32_t)*((block_count+31)/32));
   memset(mem_status, MEM_RESERVE, block_count);

   // unreserve usable mem regions
   for(int i = 0; i < 128; i++) {
      e820_entry_t *entry = &e820_table[i];
      if(entry->type == 0) break; // end of table
      if(entry->base_addr_high != 0 || entry->length_high != 0) continue; // skip 64bit mem
      uint32_t start = entry->base_addr_low;
      uint32_t end = start + entry->length_low;
      if(end != 0 && end < HEAP_KERNEL) continue;
      if(entry->type != 0x1) continue;
      start = max(start, HEAP_KERNEL);
      end = min(end, usable_end);
      // round (in case entry is non page aligned)
      start = page_align_up(start);
      end = page_align_down(end);
      if(end <= start) continue;
      // found usable region
      sprintf(buf, "Usable mem: 0x%h - 0x%h\n", start, end);
      com_write(buf);
      memory_unreserve(start, end-start);
   }
}

static inline bool valid_block(int block) {
   return block >= 0 && block < block_count;
}

static bool set_blocks(int blockStart, int noBlocks, bool value, mem_type_t type) {
   if(noBlocks <= 0 || !valid_block(blockStart) || !valid_block(blockStart+noBlocks-1))
      return false;
   int start = blockStart/32;
   int end = (blockStart+noBlocks-1)/32;
   for(int i = start; i <= end; i++) {
      int offset_bytes = (i == start) ? blockStart%32 : 0; // lo
      int skip_bytes = (i == end) ? 31-(blockStart+noBlocks-1)%32 : 0; // hi
      uint32_t mask = (0xFFFFFFFF>>skip_bytes)&(0xFFFFFFFF<<offset_bytes);
      if(value)
         block_bitmap[i] |= mask;
      else
         block_bitmap[i] &= ~mask;
   }
   for(int i = blockStart; i < blockStart + noBlocks; i++) {
      if(!value && mem_status[i] == MEM_FREE) continue; // handle overlapping e820 mem regions
      mem_status[i] = (type==MEM_HEAP&&i!=blockStart) ? (uint8_t)MEM_HEAPCONT : (uint8_t)type;
      alloc_pages += value ? 1 : -1;
   }
   return true;
}

static void memory_unreserve(uint32_t offset, int bytes) {
   int noBlocks = (bytes+(PAGE_SIZE-1))/PAGE_SIZE;  // rounding up
   int blockStart = ((int)offset-(int)HEAP_KERNEL)/PAGE_SIZE;

   set_blocks(blockStart, noBlocks, false, MEM_FREE);
}

extern void debug_printf(char *format, ...);

void kfree(void *mem) {
   if(!mem) return;
   uint32_t addr = (uint32_t)kheap_physical(mem);

   int blockStart = ((int)addr-(int)HEAP_KERNEL)/PAGE_SIZE;
   if(!valid_block(blockStart)) {
      debug_printf("Invalid free at 0x%h\n", mem);
      return;
   }
   int noBlocks = 0;

   switch(mem_status[blockStart]) {
      case MEM_FREE:
      case MEM_RESERVE:
         debug_printf("Double free detected at 0x%h\n", mem);
         kernel_panic();
         break;
      case MEM_SLAB:
         if(!kslab_is_allocated(mem)) {
            debug_printf("Bad/double slab free at 0x%h\n", mem);
            kernel_panic();
         }
         if(kdealloc(mem))
            noBlocks = 1;
         break;
      case MEM_HEAPCONT:
         debug_printf("Misaligned free at 0x%h\n", mem);
         kernel_panic();
         break;
      case MEM_HEAP:
         if((uint32_t)mem % PAGE_SIZE != 0) { // pointer inside the block's first page
            debug_printf("Misaligned free at 0x%h\n", mem);
            kernel_panic();
         }
         noBlocks++;
         while(blockStart+noBlocks < block_count) {
            if(mem_status[blockStart+noBlocks] != MEM_HEAPCONT)
               break;
            noBlocks++;
         }
         break;
   }

   if(noBlocks > 0 && set_blocks(blockStart, noBlocks, false, MEM_FREE) && blockStart < head)
      head = blockStart;
}

static inline bool block_used(int n) { return block_bitmap[n/32] & (1u << (n%32)); }

static int next_free(int n) { // first free block at or after n
   while(n < block_count) {
      uint32_t free_bits = ~block_bitmap[n/32] & (0xFFFFFFFFu << (n%32));
      if(free_bits) return (n & ~31) + __builtin_ctz(free_bits);
      n = (n & ~31) + 32;
   }
   return block_count;
}

void *kmalloc_type(int bytes, mem_type_t type) {
   if(bytes <= 0) return NULL;
   int noBlocks = (bytes + PAGE_SIZE-1)/PAGE_SIZE;
   if(noBlocks + alloc_pages > block_count) return NULL;
   int blockStart = 0;
   int blockLength = 0;
   for(int n = head; n < block_count; n++) {
      if(n%32 == 0 && block_bitmap[n/32] == 0xFFFFFFFF) { n += 31; blockLength = 0; continue; }
      if(block_used(n)) { blockLength = 0; continue; }
      if(blockLength++ == 0) blockStart = n;
      if(blockLength == noBlocks) {
         set_blocks(blockStart, noBlocks, true, type);
         if(blockStart == head) head = next_free(blockStart + noBlocks);
         return kheap_virtual((void*)(HEAP_KERNEL + blockStart*PAGE_SIZE));
      }
   }
   return NULL;
}

static void *malloc_small(int bytes) {
   if(bytes <= 0) return NULL;
   if(bytes > 256)
      return kalloc(&mem512_cache);
   if(bytes > 128)
      return kalloc(&mem256_cache);
   if(bytes > 64)
      return kalloc(&mem128_cache);
   if(bytes > 32)
      return kalloc(&mem64_cache);
   if(bytes > 16)
      return kalloc(&mem32_cache);
   return kalloc(&mem16_cache);
}

void *kmalloc(int bytes) {
   if(bytes <= 512)
      return malloc_small(bytes);

   return kmalloc_type(bytes, MEM_HEAP);
}

void *kheap_physical(void *ptr) {
   if(!ptr) return NULL;
   if((uint32_t)ptr < V_KERNEL_START) return ptr;
   return (void*)(ptr - V_KERNEL_START);
}

void *kheap_virtual(void *phys) {
   if(!phys) return NULL;
   if(!mem_high_half) return phys;
   return (void*)(phys + V_KERNEL_START);
}

// returns phys address, guaranteed to be aligned and continuous
void *page_alloc(int bytes) {
   return kheap_physical(kmalloc_type(bytes, MEM_HEAP));
}

uint32_t *memory_get_bitmap() {
   return block_bitmap;
}

uint8_t *memory_get_status() {
   return mem_status;
}

int get_allocated_blocks() {
   return alloc_pages;
}

int get_block_count() {
   return block_count;
}

bool mem_reserve(int pages) {
   int total = alloc_pages + pages;
   if(total > block_count) return false;
   alloc_pages = total;
   return true;
}

void mem_unreserve(int pages) {
   alloc_pages -= pages;
}

// utility

void memcpy_fast(void *dest, const void *src, size_t bytes) {
   // Use rep movsd for 4-byte blocks, then rep movsb for remaining bytes
   unsigned int dword_count = bytes / 4;
   unsigned int byte_remainder = bytes % 4;

   asm volatile (
      "cld\n\t"
      "rep movsl\n\t"
      "mov %3, %%ecx\n\t"
      "rep movsb"
      : "+D" (dest), "+S" (src), "+c" (dword_count)
      : "r" (byte_remainder)
      : "memory"
   );

}

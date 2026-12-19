// block cache

#include "bcache.h"
#include "ata.h"
#include "com.h"

// blocks of size 0x1000 (made up of 512 byte chunks/sectors)

#define BLOCK_SIZE 0x1000
#define BLOCK_COUNT 1024

static bcache_block_t *buckets[BLOCK_COUNT]; // hash buckets
static bcache_block_t *ring[BLOCK_COUNT];
static int ring_head = 0; // tracks the last freed block for clock algorithm
static int used_blocks = 0;

// currently allocates 4MB / 1024 blocks
// sets up 1024 buckets
// uses a write-through cache for now

static inline int bcache_hash(uint32_t addr) {
   return (addr / BLOCK_SIZE) & (BLOCK_COUNT-1);
}

void bcache_init() {
   memset(buckets, 0, sizeof(bcache_block_t*)*BLOCK_COUNT);
   memset(ring, 0, sizeof(bcache_block_t*)*BLOCK_COUNT);
}

static bcache_block_t *bcache_find(uint32_t addr) {
   int i = bcache_hash(addr);
   bcache_block_t *block = buckets[i];
   while(block) {
      if(block->id == addr / BLOCK_SIZE)
         return block;
      block = block->next;
   }
   return NULL;
}

// read entire block from disk
static bool bcache_fill(bcache_block_t *block) {
   uint32_t addr = block->id * BLOCK_SIZE;
   bool read =  ata_read_exact_into(true, true, addr, BLOCK_SIZE, block->data);
   if(!read) return false;
   return true;
}

static void bcache_remove(bcache_block_t *block) {
   int i =bcache_hash(block->id*BLOCK_SIZE);
   bcache_block_t *cur = buckets[i];
   if(cur == block) {
      buckets[i] = block->next;
      return;
   }
   while(cur) {
      if(cur->next == block) {
         cur->next = block->next;
         break;
      }
      cur = cur->next;
   }
}

static void bcache_add(bcache_block_t *block) {
   int i = bcache_hash(block->id*BLOCK_SIZE);
   bcache_block_t *cur = buckets[i];
   buckets[i] = block;
   block->next = cur;
}

static bcache_block_t *bcache_evict() {
   while(true) {
      bcache_block_t *block = ring[ring_head];
      ring_head = (ring_head+1)%BLOCK_COUNT;
      if(!block->referenced) {
         bcache_remove(block);
         return block;
      }
      block->referenced = 0;
   }
}

// find or allocate block at address
static bcache_block_t *bcache_get(uint32_t addr, bool read) {
   bcache_block_t *block = bcache_find(addr);
   if(!block) {
      if(used_blocks >= BLOCK_COUNT) {
         // cache is full
         block = bcache_evict();
         block->id = addr/BLOCK_SIZE;
         if(read && !bcache_fill(block)) return NULL;
         bcache_add(block);
      } else {
         // not full, allocate
         block = kmalloc(sizeof(bcache_block_t));
         if(!block) return NULL;
         block->id = addr/BLOCK_SIZE;
         block->data = kmalloc(BLOCK_SIZE);
         if(!block->data) {
            kfree(block);
            return NULL;
         }
         if(read && !bcache_fill(block)) {
            kfree(block->data);
            kfree(block);
            return NULL;
         }
         bcache_add(block);
         ring[used_blocks++] = block;
      }
   }
   return block;
}

static bool bcache_read_block(uint32_t addr, uint32_t size, uint8_t *buf) {
   bcache_block_t *block = bcache_get(addr, true);
   if(!block) return false;
   block->referenced = 1;
   memcpy(buf, block->data + addr % BLOCK_SIZE, size);
   return true;
}

bool bcache_read(uint32_t addr, uint32_t size, uint8_t *buf) {
   while(size > 0) {
      uint32_t read = BLOCK_SIZE - addr % BLOCK_SIZE;
      if(read > size) read = size;
      if(!bcache_read_block(addr, read, buf)) return false;
      addr += read;
      buf += read;
      size -= read;
   }
   return true;
}

static bool bcache_write_block(uint32_t addr, uint32_t size, uint8_t *buf) {
   bcache_block_t *block = bcache_get(addr, size != BLOCK_SIZE);
   if(!block) return false;
   block->referenced = 1;
   memcpy(block->data + addr % BLOCK_SIZE, buf, size);
   return true;
}

bool bcache_write(uint32_t addr, uint32_t size, uint8_t *buf) {
   // update disk
   bool success = ata_write_exact(true, true, addr, buf, size);
   // update cache
   while(size > 0) {
      uint32_t write = BLOCK_SIZE - addr % BLOCK_SIZE;
      if(write > size) write = size;
      if(!success || !bcache_write_block(addr, write, buf)) {
         // drop stale block
         bcache_block_t *block = bcache_find(addr);
         if(block) {
            bcache_remove(block);
            block->referenced = 0;
         }
      }
      addr += write;
      buf += write;
      size -= write;
   }
   return success;
}

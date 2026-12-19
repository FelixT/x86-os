#ifndef HD_H
#define HD_H

// thin wrapper around device (ata) layer

#include <stdint.h>
#include "ata.h"
#include "memory.h"
#include "bcache.h"

#define HD_FLAG_DIRECT 1u

static inline bool hd_read(uint32_t addr, uint32_t size, uint8_t *buf, uint32_t flags) {
   if(flags & HD_FLAG_DIRECT)
      return ata_read_exact_into(true, true, addr, size, buf);
   return bcache_read(addr, size, buf);
}

// size must be 512 byte aligned
static inline bool hd_write(uint32_t addr, uint32_t size, uint8_t *buf, uint32_t flags) {
   (void)flags;
   return bcache_write(addr, size, buf);
}

static inline uint8_t *hd_reada(uint32_t addr, uint32_t size, uint32_t flags) {
   uint8_t *buf = kmalloc(size);
   if(!buf) return NULL;
   bool r = hd_read(addr, size, buf, flags);
   if(!r) {
      kfree(buf);
      return NULL;
   }
   return buf;
}

#endif
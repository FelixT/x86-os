#ifndef BCACHE_H
#define BCACHE_H

#include <stdint.h>
#include <stdbool.h>

typedef struct bcache_block_t bcache_block_t;

typedef struct bcache_block_t {
    uint32_t id; // addr/BLOCK_SIZE
    uint8_t referenced; // used for 'clock' eviction
    uint8_t *data;

    bcache_block_t *next; // next in hash list
} bcache_block_t;

void bcache_init();
bool bcache_read(uint32_t addr, uint32_t size, uint8_t *buf);
bool bcache_write(uint32_t addr, uint32_t size, uint8_t *buf);

#endif
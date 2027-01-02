// basic hashmap

#include "map.h"
#include "stdlib.h"
#include "../prog.h"
#include "../../lib/string.h"

void map_init(map_t *map, uint32_t size) {
   uint32_t power = 1;
   while(power < size)
      power <<= 1;
   size = power;
   map->table = malloc(size * sizeof(map_entry_t));
   memset(map->table, 0, size * sizeof(map_entry_t));
   map->size = size;
   map->count = 0;
}

void map_free(map_t *map) {
   free(map->table);
}

uint32_t hash_fnv1a(const char *key) {
   uint32_t hash = 2166136261u;
   while (*key) {
      hash ^= (uint8_t)*key++;
      hash *= 16777619u;
   }
   return hash;
}

void map_insert(map_t *map, const char *key, void *value) {
   uint32_t index = hash_fnv1a(key) & (map->size - 1);
   uint32_t start = index;
   uint32_t deleted = map->size;
   
   while(map->table[index].occupied) {
      if(strequ(map->table[index].key, (char*)key)) {
         // update existing
         map->table[index].value = value;
         if(map->table[index].deleted) {
            map->table[index].deleted = false;
            map->count++;
         }
         return;
      }
      if(map->table[index].deleted)
         deleted = index;
      index = (index + 1) & (map->size - 1);
      if(index == start) {
         if(deleted == map->size)
            return; // table full
         index = deleted;
         break;
      }
   }
   
   // insert new
   strncpy(map->table[index].key, key, KEY_MAX_LEN);
   map->table[index].key[KEY_MAX_LEN] = '\0';
   map->table[index].value = value;
   map->table[index].occupied = true;
   map->table[index].deleted = false;
   map->count++;
}

void *map_lookup(map_t *map, const char *key) {
   uint32_t index = hash_fnv1a(key) & (map->size - 1);
   uint32_t start = index;
    
   while(map->table[index].occupied) {
      if(strequ(map->table[index].key, (char*)key)) {
         return map->table[index].deleted ? NULL : map->table[index].value;
      }
      index = (index + 1) & (map->size - 1);
      if(index == start) break;
   }
   
   return NULL;
}

bool map_remove(map_t *map, const char *key) {
   uint32_t index = hash_fnv1a(key) & (map->size - 1);
   uint32_t start = index;
   
   while(map->table[index].occupied) {
      if(strequ(map->table[index].key, (char*)key)) {
         if(map->table[index].deleted)
            return false;
         map->table[index].deleted = true;
         map->count--;
         return true;
      }
      index = (index + 1) & (map->size - 1);
      if(index == start) break;
   }
   
   return false;
}

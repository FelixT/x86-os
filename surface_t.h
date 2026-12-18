#ifndef SURFACE_T_H
#define SURFACE_T_H

#include <stdint.h>

typedef struct {
   uint16_t *buffer;
   int width;
   int height;
   int pitch; // pixels per row
} surface_t;

#endif
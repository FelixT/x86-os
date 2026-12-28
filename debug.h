#ifndef DEBUG_H
#define DEBUG_H

#include <stdint.h>

void debug_writestr(char *str);
void debug_writehex(uint32_t num);
void debug_printf(char *format, ...);

#endif
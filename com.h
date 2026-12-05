#ifndef COM_H
#define COM_H

// com1 serial port handling

#define COM1 0x3F8

#include "io.h"

// https://wiki.osdev.org/Serial_Ports
static inline void com_init() {
   outb(COM1 + 1, 0x00);
   outb(COM1 + 3, 0x80);
   outb(COM1 + 0, 0x03);
   outb(COM1 + 1, 0x00);
   outb(COM1 + 3, 0x03);
   outb(COM1 + 2, 0xC7);
   outb(COM1 + 4, 0x0B);
}

static inline void com_write_char(char c) {
   while(!(inb(COM1 + 5) & 0x20)) {} // wait until transmit buffer is empty
   outb(COM1, c);
}

static inline void com_write(char *str) {
   while(*str) {
      com_write_char(*str++);
   }
}

#endif
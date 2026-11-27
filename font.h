#ifndef FONT_H
#define FONT_H

#include <stdbool.h>

#define MAX_FONT_WIDTH 14
#define MAX_FONT_HEIGHT 14

typedef struct font_t {
   int width;
   int height;
   int padding;
   int padding_y;
   bool reversed;
   uint8_t *fontmap[256]; // 256 possible chars, map from char to pointer to letter
} __attribute__((packed)) font_t;

typedef struct cursor_t {
   char outline;
   char fill;
} cursor_t;

typedef struct fontfile_t {
   uint8_t size;
   uint8_t width;
   uint8_t height;
   uint8_t reversed;
   uint8_t padding[3];
   uint8_t chars;
} __attribute__((packed)) fontfile_t;

font_t *getFont();
void getFontLetter(font_t *font, char c, int* dest);
void font_init();
void font_load(fontfile_t *file);
int font_width(int len);
int font_str_width(char *str);
void set_font_padding(int padding);

#endif
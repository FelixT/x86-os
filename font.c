#include <stdint.h>
#include <stddef.h>

#include "font.h"
#include "memory.h"
#include "windowmgr.h"
#include "lib/maths.h"

font_t default_font = {.data = NULL};

extern uint8_t font7;

void copyFont(font_t *font, uint8_t* letter, int* dest) {
   for(int y = 0; y < font->height; y++) {
      const uint8_t *row = letter + y*font->bytes_per_line;
      uint32_t bits = 0;
      for(int b = 0; b < font->bytes_per_line; b++)
         bits |= (uint32_t)row[b] << (8*b);

      for(int x = 0; x < font->width; x++) {
         // get bit in reverse order
         int i = font->reversed ? (font->width-1)-x : x;
         dest[y*font->width+x] = (bits >> i) & 1;
      }
   }
}

void getFontLetter(font_t *font, char c, int* dest) {
   unsigned char uc = (unsigned char)c;
   if(font->fontmap[uc] != NULL)
      copyFont(font, font->fontmap[uc], dest);
   else if(uc >= 'a' && uc <= 'z' && font->fontmap[uc-'a'+'A'] != NULL)
      copyFont(font, font->fontmap[uc-'a'+'A'], dest);
   else if(font->fontmap[0] != NULL)
      copyFont(font, font->fontmap[0], dest); // null
   else
      memset(dest, 0, sizeof(int)*font->width*font->height); // no fallback glyph, draw blank
}

font_t *getFont() {
   return &default_font;
}

// keep at least 2px between the start of one char/line and the next
static inline int clamp_padding(font_t *font, int padding) {
   return min(max(-font->width + 2, padding), MAX_FONT_PADDING);
}

static inline int clamp_padding_y(font_t *font, int padding) {
   return min(max(-font->height + 2, padding), MAX_FONT_PADDING);
}

bool font_load(fontfile_t *file) {
   int bytes_per_line = (file->width+8-1)/8;
   int data_size = bytes_per_line*file->height*file->size;
   uint8_t *data = kmalloc(data_size);
   if(!data) return false;
   if(default_font.data)
      kfree(default_font.data);
   uint8_t *file_data = (uint8_t*)file->chars + file->size; // past char list
   memcpy(data, file_data, data_size);
   default_font.data = data;

   default_font.width = file->width;
   default_font.height = file->height;
   default_font.reversed = (bool)file->reversed;
   default_font.padding = clamp_padding(&default_font, default_font.padding);
   default_font.padding_y = clamp_padding_y(&default_font, default_font.padding_y);
   default_font.bytes_per_line = bytes_per_line;

   // clear existing pointers
   for(int i = 0; i < 256; i++)
      default_font.fontmap[i] = NULL;

   // set pointers
   for(int i = 0; i < file->size; i++) {
      uint8_t c = file->chars[i];

      int offset = file->height * bytes_per_line * i;
      default_font.fontmap[c] = (uint8_t*)(data + offset);
   }

   return true;
}

void font_init() {
   font_load((fontfile_t*)(&font7));
   default_font.padding = 1;
   default_font.padding_y = 2;
}

int font_width(int len) {
   return len*(getFont()->width+getFont()->padding)-getFont()->padding;
}

int font_str_width(char *str) {
   return strlen(str)*(getFont()->width+getFont()->padding)-getFont()->padding;
}

void set_font_padding(int padding) {
   default_font.padding = clamp_padding(&default_font, padding);
}

void set_font_padding_y(int padding) {
   default_font.padding_y = clamp_padding_y(&default_font, padding);
}

bool font_validate(fontfile_t *file, int fsize) {
   if(fsize < (int)sizeof(fontfile_t)) return false;
   if(file->size == 0) return false;
   if(file->width < 2 || file->width > 14 || file->height < 2 || file->height > 14) return false;
   int bytes_per_line = (file->width+8-1)/8;
   int sz = sizeof(fontfile_t) + file->size + bytes_per_line*file->height*file->size;
   if(fsize < sz) return false;
   return true;
}

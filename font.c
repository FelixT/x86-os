#include <stdint.h>
#include <stddef.h>

#include "font.h"
#include "memory.h"
#include "windowmgr.h"
#include "lib/maths.h"

font_t default_font;

extern uint8_t font7;

void copyFont(font_t *font, uint8_t* letter, int* dest) {
   for(int y = 0; y < font->height; y++) {
      //uint8_t fontrow = letter[y];

      for(int x = 0; x < font->width; x++) {
         // get bit in reverse order
         int i = font->reversed ? (font->width-1)-x : x;
         int bit = (letter[y] >> i) & 1;
         dest[y*font->width+x] = bit;
      }
   }
}

void getFontLetter(font_t *font, char c, int* dest) {
   unsigned char uc = (unsigned char)c;
   if(font->fontmap[uc] != NULL)
      copyFont(font, font->fontmap[uc], dest);
   else if(uc >= 'a' && uc <= 'z' && font->fontmap[uc-'a'+'A'] != NULL)
      copyFont(font, font->fontmap[uc-'a'+'A'], dest);
   else
      copyFont(font, font->fontmap[0], dest); // null
}

font_t *getFont() {
   return &default_font;
}

static inline int clamp_padding(font_t *font, int padding) {
   int r = max(-font->width + 2, padding);
   return max(-font->height + 2, r);
}

void font_load(fontfile_t *file) {
   default_font.width = file->width;
   default_font.height = file->height;
   default_font.reversed = (bool)file->reversed;
   default_font.padding = clamp_padding(&default_font, default_font.padding);
   uint8_t *chars = (uint8_t*)&(file->chars);

   // clear existing pointers
   for(int i = 0; i < 256; i++) {
      default_font.fontmap[i] = NULL;
   }

   for(int i = 0; i < file->size; i++) {
      unsigned char c = chars[i];

      int offset = file->size + (file->height * i);
      default_font.fontmap[(int)c] = (uint8_t*)(chars + offset);
   }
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

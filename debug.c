#include "debug.h"

#include "windowmgr.h"
#include "window.h"
#include "lib/string.h"
#include "com.h"

void debug_writestr(char *str) {
   if(getWindowCount() == 0) {
      com_write(str);
      return;  // before windowmgr init
   }
   window_writestr(str, 0, 0);
}

void debug_writehex(uint32_t num) {
   char out[20];
   uinttohexstr(num, out);
   debug_writestr("0x");
   debug_writestr(out);
}

void debug_printf(char *format, ...) {
   char buffer[512];
   va_list args;
   va_start(args, format);
   vsnprintf(buffer, 512, format, args);
   va_end(args);
   debug_writestr(buffer);
}

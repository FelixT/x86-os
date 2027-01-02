#include "prog.h"

#include "../lib/string.h"
#include "lib/stdlib.h"
#include "lib/stdio.h"

int main(int argc, char **args) {
   (void)argc;
   (void)args;

   handle_t w = get_main_window();
   printf("Calc\n");
   wm_override(WM_CHECKCMD, NULL, w);
   uint32_t start = (uint32_t)sbrk(0);
   char *buf = (char*)sbrk(0x4000);
   //sbrk(-0x3000);
   uint32_t size = (uint32_t)sbrk(0) - start;
   printf("Size 0x%h\n", size);

   while(true) {
      int r = read(0, buf, size);
      if(r <= 0) break;
      buf[r] = '\0';
      if(strequ(buf, "exit")) {
         printf("Exiting\n");
         return 0;
      }
      printf("Read string: %s\n", buf);
      int number;
      if(strstartswith(buf, "0x")) {
         number = hextouint(buf);
      } else {
         number = strtoint(buf);
      }
      printf("int: %i\nhex: %h\n", number, number);
   }

   return 0;
}
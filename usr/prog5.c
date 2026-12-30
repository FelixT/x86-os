#include "prog.h"
#include "lib/stdio.h"
#include "lib/dialogs.h"

static void callback(char *str);

static void show() {
   dialog_input("Test123", (void*)&callback);
}

static void callback(char *str) {
   printf("Yes %s\n", str);
   redraw();
   show();
}

int main(int argc, char **args) {
   (void)argc;
   (void)args;
   set_window_title("Prog5");

   show();
   
   while(true) {
      snooze();
   }
}

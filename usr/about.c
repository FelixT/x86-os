
#include <stddef.h>
#include <stdbool.h>

#include "prog.h"
#include "lib/ui/ui_mgr.h"
#include "lib/ui/ui_label.h"
#include "lib/draw.h"

int main(int argc, char **args) {
   (void)argc;
   (void)args;

   handle_t w = get_main_window();

   set_window_size(160, 60, w);
   set_window_title("About");
   wm_override(WM_DRAW, NULL, w);

   surface_t surface = get_surface();
   ui_mgr_t *ui = ui_init(&surface, w);

   ui_add(ui, create_label(10, 10, 140, 40, "f3sys v0.8.15"));
   ui_redraw(ui);
   set_window_minimised(false, get_main_window());

   while(true) {
      snooze();
   }
}
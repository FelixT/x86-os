#include "prog.h"

#include "../lib/string.h"

#include "lib/ui/ui_mgr.h"
#include "lib/ui/ui_label.h"

static surface_t s;
static ui_mgr_t *ui;

void resize() {
   s = get_surface();
   ui->surface = &s;
   ui_redraw(ui);
   end_subroutine();
}

int main(int argc, char **args) {
   (void)argc;
   (void)args;

   handle_t w = get_main_window();

   set_window_size(160, 42, w);
   set_window_position(get_surface_w(-1).width - 162, 10, get_main_window());
   set_window_title("Clock");

   s = get_surface();
   ui = ui_init(&s, w);
   wm_override(WM_DRAW, 0, w);
   wm_override(WM_RESIZE, &resize, w);

   wo_t *hour_label = create_label(10, 5, 40, 14, "HH");
   get_label(hour_label)->filled = true;
   ui_add(ui, hour_label);

   wo_t *colon_label1 = create_label(50, 7, 10, 14, ":");
   get_label(colon_label1)->bordered = false;
   ui_add(ui, colon_label1);

   wo_t *minute_label = create_label(60, 5, 40, 14, "MM");
   get_label(minute_label)->filled = true;
   ui_add(ui, minute_label);

   wo_t *colon_label2 = create_label(100, 7, 10, 14, ":");
   get_label(colon_label2)->bordered = false;
   ui_add(ui, colon_label2);

   wo_t *second_label = create_label(110, 5, 40, 14, "SS");
   get_label(second_label)->filled = true;
   ui_add(ui, second_label);

   wo_t *date_label = create_label(5, 24, 150, 14, "dd/mm/yy");
   get_label(date_label)->bordered = false;
   ui_add(ui, date_label);

   uint32_t last_seconds = -1;

   while(true) {
      uint32_t time = get_time();
      uint32_t hours = (time / 3600) % 24;
      uint32_t minutes = (time / 60) % 60;
      uint32_t seconds = time % 60;
      if(seconds == last_seconds) {
         sleep(200);
         continue;
      }
      bool new_day = (last_seconds == (uint32_t)-1) || (seconds < last_seconds);
      last_seconds = seconds;

      bool leading = hours < 10;
      if(leading) get_label(hour_label)->label[0] = '0';
      uinttostr(hours, get_label(hour_label)->label + leading);
      leading = minutes < 10;
      if(leading) get_label(minute_label)->label[0] = '0';
      uinttostr(minutes, get_label(minute_label)->label + leading);
      leading = seconds < 10;
      if(leading) get_label(second_label)->label[0] = '0';
      uinttostr(seconds, get_label(second_label)->label + leading);

      if(new_day) {
         date_t date = get_date();
         sprintf(get_label(date_label)->label, "%s%i/%s%i/%s%i", date.day<10?"0":"", date.day, date.month<10?"0":"", date.month, date.year<10?"0":"", date.year);
      }

      ui_redraw(ui);
      sleep(200);
   }
}
#include <stdint.h>
#include <stdbool.h>
#include "../lib/string.h"
#include "lib/stdio.h"
#include "lib/stdlib.h"
#include "lib/sort.h"
#include "lib/dialogs.h"
#include "lib/ui/ui_mgr.h"
#include "lib/ui/ui_button.h"
#include "lib/ui/ui_input.h"
#include "lib/ui/ui_canvas.h"

#include "prog.h"
#include "prog_bmp.h"

volatile uint16_t *framebuffer;
volatile uint32_t width;
volatile uint32_t height;
uint16_t *file_icon;
uint16_t *elf_icon;
uint16_t *font_icon;
uint16_t *folder_icon;
uint16_t *bmp_icon;
volatile int offset;
fs_dir_entry_t *dir_entries;
int dir_size;
int shown_items;
int scrollable_height = 0;

char cur_path[512];
surface_t surface;
ui_mgr_t *ui;
wo_t *wo_menu;
wo_t *wo_path;
wo_t *wo_newfile;
wo_t *wo_viewmenu;
wo_t *wo_grid = NULL;
wo_t *addnew_menu = NULL;
wo_t *view_menu = NULL;

bool gridview = true;

char tolower_c(char c) {
   if(c >= 'A' && c <= 'Z')
      c += ('a'-'A');
   return c;
}

int sort_func(const void *v1, const void *v2) {
   const fs_dir_entry_t *d1 = (const fs_dir_entry_t*)v1;
   const fs_dir_entry_t *d2 = (const fs_dir_entry_t*)v2;

   return strcmp(d1->filename, d2->filename);
}

void sort_dir() {
   if(!dir_entries) return;
   sort(dir_entries, dir_size, sizeof(fs_dir_entry_t), sort_func);
}

void get_abs_path(char *out, char *inpath) {
   if(inpath[0] == '/') {
      // absolute path
      strcpy(out, inpath);
   } else {
      // relative path
      strcpy(out, cur_path);
      if(!strequ(out, "/"))
         strcat(out, "/");
      strcat(out, inpath);
   }
}

int entry_clicked(wo_t *grid, int window, int row, int col);

void display_items() {
   clear();
   if(!dir_entries) return;
   
   int shown = 0;
   for(int i = 0; i < dir_size; i++) {
      fs_dir_entry_t *entry = &dir_entries[i];
      bool dotentry = entry->filename[0] == '.';
      if(entry->hidden && !dotentry)
         continue;

      shown++;
   }

   int cols = gridview ? (get_width()/76) : 1;
   int rows = gridview ? shown/cols+1 : shown;
   int grid_height = rows * (gridview ? 50 : 27);
   int cell_width = get_width()/cols;

   wo_t *old_grid = wo_grid;
   wo_t *grid = create_grid(0, -ui->scrolled_y, get_width(), grid_height, rows, cols);
   wo_grid = grid;

   // destroy existing
   if(old_grid && old_grid->enabled)
      destroy_wo(old_grid);

   ui_add(ui, grid);
   grid_t *grid_data = grid->data;
   grid_data->click_func = &entry_clicked;
   grid_data->bordered = false;
   grid_data->fill_hovered_empty_cells = false;

   scrollable_height = grid->height + 20;
   int w = get_width();
   if(w != (int)set_content_height(scrollable_height, -1)) {
      return;
   }

   int row = 0;
   int col = 0;
   for(int i = 0; i < dir_size; i++) {
      fs_dir_entry_t *entry = &dir_entries[i];
      bool dotentry = entry->filename[0] == '.';
      if(entry->hidden && !dotentry)
         continue;
      wo_t *label = create_label(gridview ? 0 : 25, gridview ? 24 : 2, gridview ? cell_width : 85, 23, entry->filename);
      label_t *label_data = label->data;
      label_data->padding_left = gridview ? 0 : 5;
      label_data->halign = false;
      label_data->bordered = false;
      label_data->halign = gridview;
      grid_add(grid, label, row, col);

      int icon_x = gridview ? (cell_width-20)/2 : 4;
      wo_t *icon = create_image(icon_x, 6, 20, 20, NULL);
      image_t *icon_data = icon->data;
      icon_data->white_is_transparent = true;
      grid_add(grid, icon, row, col);
      
      // draw
      if(entry->type == FS_TYPE_DIR) {
         icon_data->data = folder_icon;
         //bmp_draw((uint8_t*)folder_icon, x, y, 1, true);
      } else {
         if(strendswith(entry->filename, ".elf")) {
            icon_data->data = elf_icon;
         } else if(strendswith(entry->filename, ".fon")) {
            icon_data->data = font_icon;
         } else if(strendswith(entry->filename, ".bmp")) {
            icon_data->data = bmp_icon;
         } else {
            icon_data->data = file_icon;
         }

         if(!gridview) {
            uint32_t size = entry->file_size;
            char type[4];
            strcpy(type, "b");
            if(size > 1000) {
               strcpy(type, "kb");
               size /= 1000;
               if(size > 1000) {
                  strcpy(type, "mb");
                  size /= 1000;
               }
            }
            char sizeStr[20];
            sprintf(sizeStr, "%u %s", size, type);
            label = create_label(125, 2, 85, 23, sizeStr);
            label_data = label->data;
            label_data->padding_left = 5;
            label_data->halign = false;
            label_data->colour_txt = rgb16(160, 160, 160);
            label_data->colour_txt_hover = label_data->colour_txt;
            label_data->bordered = false;
            grid_add(grid, label, row, col);
         }
      }

      col++;
      if(col == cols) {
         row++;
         col = 0;
      }
   }

   input_t *path_data = (input_t *)wo_path->data;
   path_data->valign = true;
   set_input_text(wo_path, cur_path);

   ui_redraw(ui);
}

void refresh_dir_content() {
   if(dir_entries) {
      free(dir_entries);
      dir_entries = NULL;
   }

   dir_size = read_dir(cur_path, NULL, 0);
   if(dir_size < 0) {
      char buffer[500];
      sprintf(buffer, "Location '%s' not found", cur_path);
      dialog_msg("Error", buffer);
      dir_size = 0;
      return;
   }

   dir_entries = malloc(sizeof(fs_dir_entry_t)*dir_size);
   int read = read_dir(cur_path, dir_entries, dir_size);
   if(read < 0) {
      char buffer[500];
      sprintf(buffer, "Reading dir '%s' failed", cur_path);
      dialog_msg("Error", buffer);
      free(dir_entries);
      dir_entries = NULL;
      dir_size = 0;
      return;
   }
   if(read < dir_size)
      dir_size = read;

   sort_dir();
}

void path_callback(wo_t *wo, int window) {
   (void)wo;
   (void)window;
   input_t *path_data = (input_t *)wo_path->data;

   scroll_to(0, -1);

   char path[500];
   strcpy(path, path_data->text);
   int len = strlen(path);
   if(len > 0 && path[len-1] != '/') {
      strcat(path, "/");
   }

   int size = read_dir(path, NULL, 0);
   if(size < 0) {
      char buffer[500];
      sprintf(buffer, "Location '%s' not found", path);
      dialog_msg("Error", buffer);
   } else {
      if(dir_entries)
         free(dir_entries);
      dir_size = size;
      dir_entries = malloc(sizeof(fs_dir_entry_t)*dir_size);
      int read = read_dir(path, dir_entries, dir_size);
      if(read < 0) {
         char buffer[500];
         sprintf(buffer, "Reading dir '%s' failed", path);
         dialog_msg("Error", buffer);
         free(dir_entries);
         dir_entries = NULL;
         dir_size = 0;
      } else {
         if(read < dir_size)
            dir_size = read;
         strcpy(cur_path, path_data->text);
         sort_dir();
         offset = 0;
         display_items();
      }
   }

   end_subroutine();
}

void click(int x, int y) {

   // clicked scrollbar
   if(x > get_width()) {
      end_subroutine();
      return;
   }

   ui_click(ui, x, y);

   end_subroutine();
}

int entry_clicked(wo_t *grid, int window, int row, int col) {
   (void)window;
   int dir_index = -1;
   int i_pos = 0;

   grid_t *grid_data = grid->data;
   int search_index = row*grid_data->cols+col;
   // get index within dir
   for(int i = 0; i < dir_size; i++) {
      fs_dir_entry_t *entry = &dir_entries[i];
      bool dotentry = entry->filename[0] == '.';
      if(entry->hidden && !dotentry)
         continue;
      if(i_pos == search_index) {
         dir_index = i;
         break;
      }
      i_pos++;
   }
   
   if(dir_index == -1 || dir_index >= dir_size) {
      return 0;
   }

   fs_dir_entry_t *clicked_entry = &dir_entries[dir_index];

   if(clicked_entry->type == FS_TYPE_DIR) {
      offset = 0;
      scroll_to(0, -1);

      // update path
      if(clicked_entry->filename[0] == '.') {
         if(clicked_entry->filename[1] == '.') {
            int lastslashpos = -1;
            for(int i = 0; cur_path[i] != '\0'; i++) {
               if(cur_path[i] == '/')
                  lastslashpos = i;
            }

            if(lastslashpos > 0) {
               cur_path[lastslashpos] = '\0';
            } else if(lastslashpos == 0) {
               cur_path[1] = '\0';
            }
         } else {
            // do nothing
         }
      } else {
         int pi = strlen(cur_path);
         if(pi == 1) pi = 0;
         cur_path[pi] = '/';
         cur_path[pi+1] = '\0';
         strcat(cur_path, clicked_entry->filename);
      }

      // read dir
      refresh_dir_content();
      display_items();

      redraw();

   } else {
      // file
      char extension[4];
      strsplit(NULL, extension, clicked_entry->filename, '.');

      char fullpath[255];
      int pi = strlen(cur_path);
      for(int x = 0; x < pi; x++)
         fullpath[x] = cur_path[x];
      if(pi == 1) pi = 0;
      fullpath[pi] = '/';
      fullpath[pi+1] = '\0';
      strcat(fullpath, clicked_entry->filename);

      // handle supported extensions
      // bmp, elf, txt
      if(strequ(extension, "bmp")) {
         char **args = (char**)malloc(2*sizeof(char*));
         char elfpath[32] = "/sys/bmpview.elf";
         args[0] = malloc(strlen(elfpath)+1);
         strcpy(args[0], elfpath);
         args[1] = malloc(strlen(fullpath)+1);
         strcpy(args[1], fullpath);

         launch_task(elfpath, 2, args, false, false, NULL);
         free(args[0]);
         free(args[1]);
         free(args);
      }

      if(strequ(extension, "elf")) {
         launch_task(fullpath, 0, NULL, false, false, NULL);
      }

      if(strequ(extension, "txt") || strequ(extension, "c") || strequ(extension, "lnk")) {
         char **args = (char**)malloc(2*sizeof(char*));
         char elfpath[32] = "/sys/text.elf";
         args[0] = malloc(strlen(elfpath)+1);
         strcpy(args[0], elfpath);
         args[1] = malloc(strlen(fullpath)+1);
         strcpy(args[1], fullpath);

         launch_task(elfpath, 2, args, false, false, NULL);
         free(args[0]);
         free(args[1]);
         free(args);
      }

      if(strequ(extension, "fon")) {
         if(escalate())
            set_setting(SETTING_SYS_FONT_PATH, (uint32_t)fullpath);
         clear();
         display_items();
      }

   }

   return 1;
}

void resize(uint32_t fb, uint32_t w, uint32_t h) {
   (void)w;
   framebuffer = (uint16_t*)fb;
   surface = get_surface();
   width = surface.width;
   height = h;
   ui->surface = &surface;

   wo_menu->width = w;
   wo_menu->y = height - 20;
   wo_path->width = w - 90 - 4 - 5;
   wo_newfile->x = 4 + wo_path->width + 2;
   wo_viewmenu->x = wo_newfile->x + wo_newfile->width + 2;

   if(ui->shown_menu) {
      ui->shown_menu->visible = false;
      ui->shown_menu = NULL;
   }

   display_items();
   end_subroutine();
}

void scroll(int deltaY, int offsetY, int window) {
   (void)window;
   // clear menu
   draw_context_t context = ui_get_context(ui);
   context.clipRect.height -= wo_menu->height;
   ui_scroll_buffer_c(ui, -deltaY, context);
   wo_grid->y -= deltaY;
   if(wo_grid->hovering) {
      // unhover
      wo_grid->hovering = false;
      grid_t *grid_data = wo_grid->data;
      if(grid_data->hoveredrow > -1 && grid_data->hoveredcol > -1)
         grid_data->cells[grid_data->hoveredrow][grid_data->hoveredcol].hovering = false;
      grid_data->hoveredcol = -1;
      grid_data->hoveredrow = -1;
   }
   wo_grid->draw_func(wo_grid, context);
   wo_menu->draw_func(wo_menu, ui_get_context(ui));
   offset = offsetY/(gridview ? 36 : 27);
   ui->scrolled_y = offsetY;
   redraw();
   end_subroutine();
}

void add_file_callback(char *filename) {
   if(filename && !strequ(filename, "")) {
      char path[512];
      get_abs_path(path, filename);
      debug_println("Creating file %s", path);
      int fd = new_file(path);
      if(fd < 0) {
         char buffer[250];
         sprintf(buffer, "Failed to create file '%s'", path);
         dialog_msg("Error", buffer);
      } else {
         close(fd);
      }
      // refresh
      refresh_dir_content();
      display_items();
      redraw();
   }
}

void add_file() {
   dialog_input("Enter filename", (void*)&add_file_callback);
}

void add_folder_callback(char *name) {
   if(name && !strequ(name, "")) {
      char path[512];
      get_abs_path(path, name);
      debug_println("Creating folder %s", path);
      // actually add the dir
      if(!mkdir(path)) {
         char buffer[250];
         sprintf(buffer, "Failed to create folder '%s'", path);
         dialog_msg("Error", buffer);
      }
      // refresh
      refresh_dir_content();
      display_items();
      redraw();
   }
}

void add_folder() {
   dialog_input("Enter folder name", &add_folder_callback);
}

void keypress(uint16_t c, int window) {
   (void)window;

   bool uparrow = c == 0x100;
   bool downarrow = c == 0x101;

   if(uparrow || downarrow) {
      int scroll_offset = ui->scrolled_y;
      if(uparrow)
         scroll_offset-=15;
      else
         scroll_offset+=15;

      if(scroll_offset < 0) offset = 0;
      if(scroll_offset >= scrollable_height - ui->surface->height) offset = scrollable_height - ui->surface->height;

      scroll_to(scroll_offset, -1);
   }

   ui_keypress(ui, c);

   end_subroutine();

}

void release(int x, int y, int window) {
   (void)window;
   ui_release(ui, x, y);
   end_subroutine();
}

void hover(int x, int y) {
   ui_hover(ui, x, y);
   draw_context_t context = ui_get_context(ui);
   wo_menu->draw_func(wo_menu, context);
   if(ui->shown_menu)
      ui->shown_menu->draw_func(ui->shown_menu, context);
   redraw();
   end_subroutine();
}

int rightclicked_index = -1;

void rightclick(int x, int y) {
   bool menu_visible = ui->default_menu && ui->default_menu->visible;

   if(ui->default_menu) {
      // see where we clicked to determine if we can open/rename
      grid_t *grid_data = wo_grid->data;
      ui_hover(ui, x, y);
      int search_index = grid_data->hoveredrow*grid_data->cols+grid_data->hoveredcol;

      if(dir_entries == NULL) end_subroutine();

      int index = -1;
      int i_pos = 0;
      for(int i = 0; i < dir_size; i++) {
         fs_dir_entry_t *entry = &dir_entries[i];
         bool dotentry = entry->filename[0] == '.';
         if(entry->hidden && !dotentry)
            continue;
         if(i_pos == search_index && !dotentry)
            index = i;
         i_pos++;
      }
      if(search_index >= i_pos) index = -1; // clicked empty space
      rightclicked_index = index;
      menu_t *menu = ui->default_menu->data;
      menu->items[0].enabled = index > -1; // open
      menu->items[1].enabled = index > -1; // rename
      menu->items[2].enabled = index > -1; // delete
   }
   if(menu_visible) {
      display_items();
      ui->default_menu->visible = false;
      ui_rightclick(ui, x, y);
   } else {
      display_items();
      ui_draw(ui);
      ui_rightclick(ui, x, y);
   }
   redraw();
   end_subroutine();
}

void mouseout() {
   ui_hover(ui, -1, -1);
   ui_redraw(ui);
   end_subroutine();
}

void rename_callback(char *out) {
   fs_dir_entry_t *entry = &dir_entries[rightclicked_index];
   char buffer[256];
   strcpy(buffer, cur_path);
   if(!strendswith(buffer, "/"))
      strcat(buffer, "/");
   strcat(buffer, entry->filename);
   debug_println("Renaming %s to %s", buffer, out);
   rename(buffer, out);
   // refresh
   refresh_dir_content();
   clear();
   display_items();
}

void rename_menuclick(wo_t *item, int index, int window) {
   (void)item;
   (void)index;
   (void)window;
   char dialog[256];
   fs_dir_entry_t *entry = &dir_entries[rightclicked_index];
   sprintf(dialog, "Rename %s '%s'", entry->type == FS_TYPE_DIR ? "folder" : "file", entry->filename);
   dialog_input(dialog, &rename_callback);
}

void open_menuclick(wo_t *item, int index, int window) {
   (void)index;
   (void)window;
   item->visible = false;
   click(item->x, item->y);
}

void view_grid(wo_t *item, int index, int window) {
   (void)item;
   (void)index;
   (void)window;
   gridview = true;
   display_items();
}

void view_list(wo_t *item, int index, int window) {
   (void)item;
   (void)index;
   (void)window;
   gridview = false;
   display_items();
}

void settings() {
   dialog_window_settings(-1, "File Manager");
}

void quit_callback() {
   close_window(-1);
   exit(0);
}

void quit() {
   dialog_yesno("Quit Files", "Are you sure you want to quit files", &quit_callback);
}

void show_add_menu(wo_t *wo, int window) {
   (void)window;
   if(!addnew_menu) {
      wo_t *menu = create_menu(wo_menu->width - 70, wo_menu->y - 40, 70, 40);
      add_menu_item(menu, "New file", (void*)&add_file);
      add_menu_item(menu, "New folder", (void*)&add_folder);
      resize_menu(menu);
      menu->x = wo_menu->width - menu->width; // resize_menu content-sizes the width
      menu->y = wo_menu->y - menu->height;
      if(wo->x < menu->x)
         menu->x = wo->x;
      ui_add(ui, menu);
      addnew_menu = menu;
      ui->shown_menu = addnew_menu;
   } else {
      addnew_menu->visible = !addnew_menu->visible;
      if(addnew_menu->visible) {
         addnew_menu->x = wo_menu->width - addnew_menu->width;
         addnew_menu->y = wo_menu->y - addnew_menu->height;
         if(wo->x < addnew_menu->x)
            addnew_menu->x = wo->x;
         ui->shown_menu = addnew_menu;
      }
      ((menu_t*)addnew_menu->data)->selected_index = -1;
      display_items();
   }
   ui_redraw(ui);
}

void show_view_menu(wo_t *wo, int window) {
   (void)window;
   if(!view_menu) {
      wo_t *menu = create_menu(wo_menu->width - 70, wo_menu->y - 40, 70, 40);
      add_menu_item(menu, "View list", (void*)&view_list);
      add_menu_item(menu, "View grid", (void*)&view_grid);
      resize_menu(menu);
      menu->x = wo_menu->width - menu->width; // resize_menu content-sizes the width
      menu->y = wo_menu->y - menu->height;
      if(wo->x < menu->x)
         menu->x = wo->x;
      ui_add(ui, menu);
      view_menu = menu;
      ui->shown_menu = view_menu;
   } else {
      view_menu->visible = !view_menu->visible;
      if(view_menu->visible) {
         view_menu->x = wo_menu->width - view_menu->width;
         view_menu->y = wo_menu->y - view_menu->height;
         if(wo->x < view_menu->x)
            view_menu->x = wo->x;
         ui->shown_menu = view_menu;
      }
      ((menu_t*)view_menu->data)->selected_index = -1;
      display_items();
   }
   ui_redraw(ui);
}

void get_full_path(char *out, int index) {
   fs_dir_entry_t *entry = &dir_entries[index];
   strcpy(out, cur_path);
   if(!strequ(cur_path, "/"))
      strcat(out, "/");
   strcat(out, entry->filename);
}

void rmdir_recursive(char *path) {
   int size = read_dir(path, NULL, 0);
   if(size < 0)
      return;
   fs_dir_entry_t *entries = malloc(size*sizeof(fs_dir_entry_t));
   int read = read_dir(path, entries, size);
   if(read < 0) {
      free(entries);
      return;
   }
   if(read < size)
      size = read;
   debug_println("Recursively deleting %s with %i items", path, size);
   for(int i = 2; i < size; i++) {
      fs_dir_entry_t *subentry = &entries[i];
      char *subpath = malloc(512);
      strcpy(subpath, path);
      if(!strendswith(subpath, "/"))
         strcat(subpath, "/");
      strcat(subpath, subentry->filename);
      if(subentry->type == FS_TYPE_DIR) {
         rmdir_recursive(subpath);
      } else {
         unlink(subpath);
      }
      free(subpath);
   }
   free(entries);
   rmdir(path);
}

int delete_item;

void delete_confirm() {
   fs_dir_entry_t *entry = &dir_entries[delete_item];
   char path[512];
   get_full_path(path, delete_item);
   debug_println("Deleting %s", path);
   if(entry->type == FS_TYPE_DIR) {
      rmdir_recursive(path);
   } else {
      unlink(path);
   }
   // refresh
   refresh_dir_content();
   clear();
   display_items();
}

void delete() {
   if(rightclicked_index == -1) return;
   delete_item = rightclicked_index;
   fs_dir_entry_t *entry = &dir_entries[delete_item];
   char path[512];
   get_full_path(path, delete_item);
   char buffer[256];
   if(entry->type == FS_TYPE_DIR) {
      int dir_size = read_dir(path, NULL, 0);
      if(dir_size < 0) return;
      debug_println("Deleting folder %s with %i items", path, dir_size - 2);
      sprintf(buffer, "Are you sure you want to delete\nfolder '%s' and its %i subitems", entry->filename, dir_size - 2);
   } else {
      sprintf(buffer, "Are you sure you want to delete\nfile '%s'?", entry->filename);
   }
   dialog_yesno("Confirm delete", buffer, &delete_confirm);
}

void _start(int argc, char **args) {
   (void)argc;
   (void)args;

   // init
   set_window_size(310, 210, -1);
   set_window_title("File Manager");

   surface = get_surface();
   ui = ui_init(&surface, -1);

   if(argc < 2)
      strcpy(cur_path, "/");
   else
      strncpy(cur_path, args[1], sizeof(cur_path)-1);

   dir_size = read_dir(cur_path, NULL, 0);
   bool read = dir_size >= 0;
   if(read)
      dir_entries = malloc(dir_size*sizeof(fs_dir_entry_t));
   int read_count = read ? read_dir(cur_path, dir_entries, dir_size) : -1;
   if(read_count < 0) {
      printf("Couldn't read starting dir '%s'\n", cur_path);
      exit(1);
   }
   if(read_count < dir_size)
      dir_size = read_count;
   sort_dir();
   offset = 0;
   
   file_icon = dialog_load_icon("/bmp/file20.bmp", NULL, NULL);
   if(!file_icon) {
      write_str("File icon not found\n");
      exit(0);
   }
   elf_icon = dialog_load_icon("/bmp/elf20.bmp", NULL, NULL);
   if(!elf_icon) {
      write_str("ELF icon not found\n");
      exit(0);
   }
   font_icon = dialog_load_icon("/bmp/font20.bmp", NULL, NULL);
   if(!font_icon) {
      write_str("Font icon not found\n");
      exit(0);
   }
   folder_icon = dialog_load_icon("/bmp/folder20.bmp", NULL, NULL);
   if(!folder_icon) {
      write_str("Folder icon not found\n");
      exit(0);
   }
   bmp_icon = dialog_load_icon("/bmp/bmp20.bmp", NULL, NULL);
   if(!bmp_icon) {
      write_str("BMP icon not found\n");
      exit(0);
   }

   framebuffer = (uint16_t*)(get_surface().buffer);

   create_scrollbar(&scroll, -1);
   wm_override(WM_KEYPRESS, &keypress, -1);
   wm_override(WM_CLICK, &click, -1);
   wm_override(WM_DRAW, 0, -1);
   wm_override(WM_RESIZE, &resize, -1);
   wm_override(WM_MOUSERELEASE, &release, -1);
   wm_override(WM_HOVER, &hover, -1);
   wm_override(WM_RIGHTCLICK, &rightclick, -1);
   wm_override(WM_MOUSEOUT, &mouseout, -1);
   width = get_surface().width;
   height = get_height();

   int displayedwidth = get_width();

   wo_menu = create_canvas(0, height - 20, displayedwidth, 20);
   wo_menu->fixed = true;
   canvas_t *menu_data = (canvas_t *)wo_menu->data;
   menu_data->bordered = false;

   int x = 4;
   int y = 2;
   
   wo_path = create_input(x, y, displayedwidth - 90 - 4 - 5, 16);
   set_input_text(wo_path, cur_path);
   input_t *path_data = (input_t *)wo_path->data;
   path_data->return_func = &path_callback;
   canvas_add(wo_menu, wo_path);
   x += wo_path->width + 2;

   wo_newfile = create_button(x, y, 45, 16, "Add");
   set_button_release(wo_newfile, &show_add_menu);
   canvas_add(wo_menu, wo_newfile);
   x += wo_newfile->width + 2;

   wo_viewmenu = create_button(x, y, 45, 16, "View");
   set_button_release(wo_viewmenu, &show_view_menu);
   canvas_add(wo_menu, wo_viewmenu);
   x += wo_newfile->width + 2;

   display_items();
   ui_add(ui, wo_menu);
   ui_redraw(ui);

   // setup rightclick menu
   ui->default_menu = create_menu(0, 0, 80, 90);
   ui->default_menu->visible = false;
   add_menu_item(ui->default_menu, "Open", &open_menuclick);
   add_menu_item(ui->default_menu, "Rename", &rename_menuclick);
   add_menu_item(ui->default_menu, "Delete", (void*)&delete);
   add_menu_item(ui->default_menu, "New file", (void*)&add_file);
   add_menu_item(ui->default_menu, "New folder", (void*)&add_folder);
   add_menu_item(ui->default_menu, "Settings", (void*)&settings);
   add_menu_item(ui->default_menu, "Quit", (void*)&quit);
   resize_menu(ui->default_menu);

   // main program loop
   while(true) {
      snooze();
   }

   exit(0);

}
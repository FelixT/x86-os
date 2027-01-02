#include "prog.h"
#include <stdarg.h>
#include "../lib/string.h"
#include "lib/stdio.h"
#include "lib/stdlib.h"
#include "lib/sort.h"

char path[MAX_PATH] = "/";

void get_abs_path(char *buf, char *arg) {
   if(arg[0] == '/') {
      strcpy(buf, arg);
   } else {
      buf[0] = '\0';
      strcat(buf, path);
      if(!strequ(buf, "/"))
         strcat(buf, "/");
      strcat(buf, arg);
   }
}

void term_cmd_default(char *command) {
   printf("Command not found: %s\n", command);
}

void term_cmd_help() {
   // todo: mouse, tasks, prog1, prog2, files, viewbmp, test, desktop, mem, padding, redrawall
   write_str("\n");
   printf(" CLEAR, EXIT, ECHO <str>\n");
   printf(" LAUNCH<W> path, TASKS\n");
   printf(" FILES <path>, TEXT <path>\n");
   printf(" FAPPEND path buffer\n");
   printf(" FWRITE path buffer\n");
   printf(" FREAD path\n");
   printf(" LS, CD path, PWD\n");
   printf(" CAT path, TOUCH path\n");
   printf(" MKDIR path, RENAME path newname\n");
   printf(" DMPMEM addr <bytes>\n");
   printf(" FONT path, RGBHEX r g b\n");
   printf(" BG colour, BGIMG path\n\n");
}

void term_cmd_clear() {
   clear();
   printf("User Terminal at %s\n", path);
   redraw();
}

void term_cmd_echo(char *arg) {
   printf("%s\n", arg);
}

void term_cmd_files(char *arg) {
   char *exe_path = "/sys/files.elf";
   int launch_argc = 2;
   char path_arg[MAX_PATH];
   if(strlen(arg) > 0)
      get_abs_path(path_arg, arg);
   else
      strcpy(path_arg, path);
   char **launch_args = malloc(sizeof(char*)*launch_argc);
   launch_args[0] = exe_path;
   launch_args[1] = path_arg;
   launch_task(exe_path, launch_argc, launch_args, false, false, NULL);
   free(launch_args);
}

uint32_t argtouint(char *str) {
   uint32_t num = 0;
   if(strstartswith(str, "0x")) {
      str+=2;
      while(*str != '\0') {
         if(*str >= '0' && *str <= '9')
            num = (num << 4) + (*str - '0');
         else if(*str >= 'A' && *str <= 'F')
            num = (num << 4) + (*str - 'A' + 10);
         else if(*str >= 'a' && *str <= 'f')
            num = (num << 4) + (*str - 'a' + 10);
         str++;
      }
   } else {
      while(*str != '\0') {
         if(*str >= '0' && *str <= '9')
            num = (num * 10) + (*str - '0');
         str++;
      }
   }
   return num;
}

void term_cmd_font(char *arg) {
   if(!escalate()) {
      printf("Changing the font needs privilege\n");
      return;
   }
   if(!set_setting(SETTING_SYS_FONT_PATH, (uint32_t)arg))
      printf("Couldn't load font %s\n", arg);
}

void term_cmd_viewbmp(char *arg) {
   char **args = (char**)malloc(sizeof(char*) * 1);
   args[0] = arg;
   launch_task("/sys/bmpview.elf", 1, args, false, false, NULL);
   free(args);
}

void term_cmd_fread(char *arg) {
   char path[MAX_PATH];
   get_abs_path(path, arg);
   FILE *f = fopen(path, "r");
   if(!f) {
      printf("File not found\n");
      return;
   }
   int size = fsize(fileno(f));
   char *buffer = malloc(size);
   int read = (int)fread(buffer, 1, size, f);
   fclose(f);
   if(read == size) {
      printf("File size %i loaded into 0x%h\n", size, (uint32_t)buffer);
   } else {
      printf("Couldn't read file\n");
      free(buffer);
   }
}

void term_cmd_dmpmem(char *arg) {
   //arg1 = addr
   //arg2 = bytes

   int bytes = 32;
   int rowlen = 8;
   char arg2[10];

   if(strsplit(arg, arg2, arg, ' ')) {
      bytes = stoi((char*)arg2);
   }
   uint32_t addr = argtouint((char*)arg);
   printf("%i bytes at %u\n", bytes, addr);

   char *buf = (char*)malloc(rowlen);
   buf[rowlen] = '\0';
   uint8_t *mem = (uint8_t*)addr;
   for(int i = 0; i < bytes; i++) {
      if(mem[i] <= 0x0F)
         printf("0");
      printf("%h ", mem[i]);
      buf[i%rowlen] = mem[i];

      if((i%rowlen) == (rowlen-1) || i==(bytes-1)) {
         for(int x = 0; x < rowlen; x++) {
            if(buf[x] != '\n')
               printf("%c", buf[x]);
         }
         printf("\n");
      }
   }
   free(buf);
}

void term_get_args(char *arg, char **args, int *argc) {
   char *p = arg;
   char temp[256];
   temp[0] = '\0';
   bool hit_limit = false;
   while(strsplit(temp, p, p, ' ')) {
      args[*argc] = (char*)malloc(strlen(temp) + 1);
      strcpy(args[*argc], temp);
      (*argc)++;
      if(*argc >= 10) {
         hit_limit = true;
         break;
      }
   }
   if(!hit_limit && temp[0] != '\0' && *argc < 10) {
      args[*argc] = (char*)malloc(strlen(temp) + 1);
      strcpy(args[*argc], temp);
      (*argc)++;
   }
}

void term_cmd_launch(char *arg, bool copy) {
   char patharg[MAX_PATH];
   char fullpath[MAX_PATH];
   char args[256];
   if(strsplit(patharg, args, arg, ' ')) {
      printf("Launching %s with args %s\n", patharg, args);
      // has args
      char **arglist = (char**)malloc(sizeof(char*) * 12);
      int argc = 0;
      // set path as first arg
      get_abs_path(fullpath, patharg);
      arglist[argc] = (char*)malloc(strlen(fullpath) + 1);
      strcpy(arglist[argc], fullpath);
      argc++;
      term_get_args(args, arglist, &argc);
      launch_task(fullpath, argc, arglist, copy, false, NULL);
      for(int i = 0; i < argc; i++)
         free(arglist[i]);
      free(arglist);
   } else {
      get_abs_path(fullpath, arg);
      char **arglist = (char**)malloc(sizeof(char*) * 1);
      arglist[0] = (char*)malloc(strlen(fullpath) + 1);
      strcpy(arglist[0], fullpath);
      launch_task(fullpath, 1, arglist, copy, false, NULL);
      free(arglist[0]);
      free(arglist);
   }
}

void term_cmd_text(char *arg) {
   char *exe_path = "/sys/text.elf";
   char **args = malloc(sizeof(char*) * 2);
   char path_arg[MAX_PATH];
   if(strlen(arg) > 0)
      get_abs_path(path_arg, arg);
   else
      strcpy(path_arg, arg);
   args[0] = exe_path;
   args[1] = path_arg;
   launch_task(exe_path, 2, args, false, false, NULL);
   free(args);
}

void term_cmd_rgbhex(char *arg) {
   char first[5];
   char second[5];
   char third[5];
   strsplit(first, arg, arg, ' ');
   strsplit(second, third, arg, ' ');
   int r = stoi(first);
   int g = stoi(second);
   int b = stoi(third);
   int n = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
   printf("0x%h\n", n);
}

int sort_dir(const void *v1, const void *v2) {
   const fs_dir_entry_t *d1 = (const fs_dir_entry_t*)v1;
   const fs_dir_entry_t *d2 = (const fs_dir_entry_t*)v2;

   return strcmp(d1->filename, d2->filename);
}

void term_cmd_ls(char *arg) {
   char *p = arg;
   if(strequ(p, ""))
      p = path;

   int file_count = read_dir(p, 0, NULL);
   if(file_count < 0) {
      printf("couldn't find dir %s\n", p);
      return;
   }
   fs_dir_entry_t *entries = malloc(file_count * sizeof(fs_dir_entry_t));
   int read = read_dir(p, file_count, entries);
   if(read < 0) {
      free(entries);
      printf("couldn't read dir\n");
      return;
   }
   if(read < file_count)
      file_count = read;

   sort(entries, file_count, sizeof(fs_dir_entry_t), sort_dir);
   
   for(int i = 0; i < file_count; i++) {
      fs_dir_entry_t *entry = &entries[i];
      if(entry->hidden)
         continue;
      char filename_padded[16];
      memset(filename_padded, ' ', 15);
      memcpy(filename_padded, entry->filename, strlen(entry->filename));
      filename_padded[15] = '\0';
      printf(" %s", filename_padded);
      if(entry->type == FS_TYPE_DIR) {
         printf(" DIR");
      } else {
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
         printf(" %i %s", size, type);
      }
      printf("\n");
   }

   free(entries);
}

void term_cmd_cd(char *arg) {
   char newpath[MAX_PATH];
   strcpy(newpath, path);
   if(strequ(arg, "..") || strequ(arg, "../")) {
      // go up one directory
      int len = strlen(newpath);
      for(int i = len-1; i >= 0; i--) {
         if(newpath[i] == '/') {
            newpath[i] = '\0';
            break;
         }
      }
   } else if(strequ(arg, ".") || arg[0] == '\0' || strequ(arg, "./")) {
      // do nothing
   } else if(arg[0] == '/') {
      // absolute path
      strcpy(newpath, arg);
   } else{
      if(!strequ(newpath, "/"))
         strcat(newpath, "/");
      strcat(newpath, arg);
   }
   if(strequ(newpath, ""))
      strcat(newpath, "/");
   // check dir exists
   handle_t dir = open(newpath, FS_RIGHTS_R, 0);
   if(dir < 0) {
      printf("Couldn't open %s\n", newpath);
      return;
   }
   uint32_t type;
   if(!hcontrol(dir, FS_CTRL_TYPE, 0, &type) || type != FS_TYPE_DIR) {
      printf("Couldn't open %s\n", newpath);
      close(dir);
      return;
   }
   close(dir);
   strcpy(path, newpath);
   printf("Changed directory to %s\n", path);
}

void term_cmd_touch(char *arg) {
   char path[MAX_PATH];

   get_abs_path(path, arg);

   int fd = open(path, FS_RIGHTS_W, FS_FLAG_CREATE);
   if(fd < 0) {
      printf("Failed to create file '%s'\n", path);
   } else {
      close(fd);
   }
}

void term_cmd_pwd() {
   printf("%s\n", path);
   return;
}

void term_cmd_cat(char *arg) {
   char path[MAX_PATH];
   get_abs_path(path, arg);
   FILE *f = fopen(path, "r");
   if(!f) {
      printf("File %s not found\n", path);
      return;
   }
   int size = fsize(fileno(f));
   printf("Opened file '%s' with size %u\n", path, size);
   char *buf = (char*)malloc(size+1);
   if((int)fread(buf, 1, size, f) != size) {
      printf("Couldn't read file\n");
      free(buf);
      fclose(f);
      return;
   }
   buf[size] = '\0';
   printf("%s\n", buf);
   free(buf);
   fclose(f);
   printf("Closed file\n");
}

void term_cmd_hexdmp(char *arg) {
   char path[MAX_PATH];
   get_abs_path(path, arg);
   FILE *f = fopen(path, "r");
   if(!f) {
      printf("File %s not found\n", path);
      return;
   }
   int size = fsize(fileno(f));
   printf("Opened file '%s' with size %u\n", path, size);
   unsigned char *buf = (unsigned char*)malloc(size+1);
   if((int)fread(buf, 1, size, f) != size) {
      printf("Couldn't read file\n");
      free(buf);
      fclose(f);
      return;
   }

   // dump 16 bytes per line, each as two hex digits (%h doesn't zero-pad)
   const char *hex = "0123456789ABCDEF";
   char line[16*3 + 2];
   for(int i = 0; i < size; i += 16) {
      int n = 0;
      for(int j = i; j < size && j < i + 16; j++) {
         line[n++] = hex[buf[j] >> 4];
         line[n++] = hex[buf[j] & 0xF];
         line[n++] = ' ';
      }
      line[n++] = '\n';
      line[n] = '\0';
      printf("%h: %s", i, line);
   }
   free(buf);
   fclose(f);
}

void term_cmd_fappend(char *arg) {
   char path[MAX_PATH];
   char patharg[MAX_PATH];
   char buffer[256];
   strsplit(patharg, buffer, arg, ' ');
   get_abs_path(path, patharg);
   
   FILE *f = fopen(path, "a");
   if(!f) {
      printf("File '%s' not found\n", path);
      return;
   }
   int size = fsize(fileno(f));
   printf("Opened file '%s' with size %u\n", path, size);
   fwrite(buffer, strlen(buffer), 1, f);
   fclose(f);
   printf("Closed file\n");
}

void term_cmd_fwrite(char *arg) {
   char path[MAX_PATH];
   char patharg[MAX_PATH];
   char buffer[256];
   strsplit(patharg, buffer, arg, ' ');
   get_abs_path(path, patharg);
   
   FILE *f = fopen(path, "w");
   int size = fsize(fileno(f));
   printf("Opened file '%s' with size %u\n", path, size);
   int c = fwrite(buffer, strlen(buffer), 1, f);
   printf("Wrote %u bytes\n", c);
   fclose(f);
   printf("Closed file\n");
}

void term_cmd_mkdir(char *arg) {
   char path[MAX_PATH];
   get_abs_path(path, arg);

   if(!mkdir(path)) {
      printf("Failed to create directory '%s'\n", path);
   }
}

void term_cmd_rename(char *arg) {
   char path[MAX_PATH];
   char newname[40];

   if(!strsplit(path, newname, arg, ' ')) {
      printf("Usage: RENAME path newname\n");
      return;
   }

   char fullpath[MAX_PATH];
   get_abs_path(fullpath, path);
   if(!rename(fullpath, newname))
      printf("Renaming '%s' to '%s' failed\n", fullpath, newname);
}

void term_cmd_tasks() {
   int tasks_count = get_tasks(NULL, 0);
   api_task_t *tasks = malloc(tasks_count*sizeof(api_task_t));
   int read = get_tasks(tasks, tasks_count);
   if(read < tasks_count)
      tasks_count = read;
   for(int i = 0; i < tasks_count; i++) {
      api_task_t *task = &tasks[i];
      if(!task->enabled) continue;
      printf("\nTask %i: ", task->id);
      if(task->parentid == task->id) {
         char *name = strlen(task->main_window_name) > 0 ? task->main_window_name : task->exe_path;
         printf("%s (allc %i pages / heap size 0x%h) ", name, task->no_allocated, task->heap_end - task->heap_start);
      } else {
         printf("(parent %i) ", task->parentid);
      }
      if(task->paused)
         printf("paused");
   }
   free(tasks);
   printf("\n");
}

void term_cmd_exit() {
   exit(0);
}

void term_cmd_bg(char *arg) {
   if(!escalate()) {
      printf("Changing settings requires privilege\n");
      return;
   }
   uint16_t colour = (uint16_t)strtoint(arg);
   set_setting(SETTING_BGCOLOUR, colour);
}

void term_cmd_bgimg(char *arg) {
   if(!escalate()) {
      printf("Changing settings requires privilege\n");
      return;
   }
   char path[MAX_PATH];
   get_abs_path(path, arg);
   if(!set_setting(SETTING_DESKTOP_BGIMG_PATH, (uint32_t)path))
      printf("Couldn't set bgimg to %s\n", path);
}

void term_pipe(char *arg1, char *arg2) {
   bool arg1_args = strchr(arg1, ' ') != NULL;
   bool arg2_args = strchr(arg2, ' ') != NULL;

   char *args1[10];
   char *args2[10];
   int argc1 = 1;
   int argc2 = 1;
   char path[MAX_PATH];
   char path1[MAX_PATH];
   char path2[MAX_PATH];

   if(arg1_args) {
      strsplit(path, arg1, arg1, ' ');
      get_abs_path(path1, path);
      term_get_args(arg1, args1, &argc1);
   } else {
      get_abs_path(path1, arg1);
   }
   args1[0] = path1;

   if(arg2_args) {
      strsplit(path, arg2, arg2, ' ');
      get_abs_path(path2, path);
      term_get_args(arg2, args2, &argc2);
   } else {
      get_abs_path(path2, arg2);
   }
   args2[0] = path2;

   // create pipe
   int fds[2];
   pipe(&fds[0], &fds[1]);

   uint32_t flags = LAUNCH_NO_WINDOW|LAUNCH_PAUSED|LAUNCH_HANDLE;

   // launch task 1
   handle_t file1_h = open(path1, FS_RIGHTS_R, 0);
   if(file1_h < 0) {
      printf("Failed to launch %s\n", path1);
      close(fds[0]);
      close(fds[1]);
      return;
   }
   msg_handle_t root_msg = {.handle = get_root(), .rights = KOBJ_RIGHT_SAME, .flags = 0};
   api_launch_info_t info1 = {.h = file1_h, .argc = argc1, .args = args1, .flags = flags, .handle_count = 0, .stdio_handles = {STDIO_INHERIT, fds[1], STDIO_INHERIT}, .root = root_msg};
   handle_t prog1_h;
   int prog1_id = launch_task_obj(info1, &prog1_h);
   close(file1_h);
   if(prog1_id < 0) {
      printf("Failed to launch %s\n", path1);
      close(fds[0]);
      close(fds[1]);
      return;
   }
   close(fds[1]); // parent no longer needs write end, child has its own copy

   // launch task 2
   handle_t file2_h = open(path2, FS_RIGHTS_R, 0);
   if(file2_h < 0) {
      printf("Failed to launch %s\n", path2);
      close(fds[0]);
      hcontrol(prog1_h, PROCESS_CTRL_KILL, 0, NULL);
      hrelease(prog1_h);
      return;
   }
   api_launch_info_t info2 = {.h = file2_h, .argc = argc2, .args = args2, .flags = flags, .handle_count = 0, .stdio_handles = {fds[0], STDIO_INHERIT, STDIO_INHERIT}, .root = root_msg};
   handle_t prog2_h;
   int prog2_id = launch_task_obj(info2, &prog2_h);
   close(file2_h);
   close(fds[0]);
   if(prog2_id < 0) {
      printf("Failed to launch %s\n", path2);
      hcontrol(prog1_h, PROCESS_CTRL_KILL, 0, NULL);
      hrelease(prog1_h);
      return;
   }

   hcontrol(prog1_h, PROCESS_CTRL_UNPAUSE, 0, NULL);
   hcontrol(prog2_h, PROCESS_CTRL_UNPAUSE, 0, NULL);
   hrelease(prog1_h);
   hrelease(prog2_h);
}

void checkcmd(char *buffer) {

   bool args = strchr(buffer, ' ') != NULL;
   bool pipe = strchr(buffer, '|') != NULL;

   char command[128];
   char arg[128];
   if(pipe) {
      strsplit(command, arg, buffer, '|');
      term_pipe(command, arg);
      end_subroutine();
      return;
   } else if(args) {
      strsplit(command, arg, buffer, ' ');
   } else {
      strcpy(command, buffer);
      arg[0] = '\0';
   }
   strtoupper(command);

   if(strequ(command, "HELP"))
      term_cmd_help();
   else if(strequ(command, "CLEAR"))
      term_cmd_clear();
   else if(strequ(command, "FREAD"))
      term_cmd_fread(arg);
   else if(strequ(command, "FILES")) 
      term_cmd_files(arg);
   else if(strequ(command, "FONT"))
      term_cmd_font(arg);
   else if(strequ(command, "VIEWBMP"))
      term_cmd_viewbmp(arg);
   else if(strequ(command, "DMPMEM"))
      term_cmd_dmpmem(arg);
   else if(strequ(command, "LAUNCH"))
      term_cmd_launch(arg, true);
   else if(strequ(command, "LAUNCHW"))
      term_cmd_launch(arg, false);
   else if(strequ(command, "TEXT"))
      term_cmd_text(arg);
   else if(strequ(command, "RGBHEX"))
      term_cmd_rgbhex(arg);
   else if(strequ(command, "LS"))
      term_cmd_ls(arg);
   else if(strequ(command, "CD"))
      term_cmd_cd(arg);
   else if(strequ(command, "TOUCH"))
      term_cmd_touch(arg);
   else if(strequ(command, "PWD"))
      term_cmd_pwd();
   else if(strequ(command, "CAT"))
      term_cmd_cat(arg);
   else if(strequ(command, "HEXDMP"))
      term_cmd_hexdmp(arg);
   else if(strequ(command, "FAPPEND"))
      term_cmd_fappend(arg);
   else if(strequ(command, "FWRITE"))
      term_cmd_fwrite(arg);
   else if(strequ(command, "MKDIR"))
      term_cmd_mkdir(arg);
   else if(strequ(command, "RENAME"))
      term_cmd_rename(arg);
   else if(strequ(command, "TASKS"))
      term_cmd_tasks();
   else if(strequ(command, "EXIT"))
      term_cmd_exit();
   else if(strequ(command, "ECHO"))
      term_cmd_echo(arg);
   else if(strequ(command, "BG"))
      term_cmd_bg(arg);
   else if(strequ(command, "BGIMG"))
      term_cmd_bgimg(arg);
   else
      term_cmd_default(command);


   end_subroutine();
}

int main(int argc, char **args) {
   set_window_title("User Terminal");

   strcpy(path, "/");
   printf("User Terminal at %s\n", path);
   redraw();

   if(argc > 1) {
      checkcmd(args[1]);
      exit(0);
   }

   wm_override(WM_CHECKCMD, &checkcmd, get_main_window());

   while(true) {
      yield();
   }
}

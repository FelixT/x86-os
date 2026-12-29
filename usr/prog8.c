#include "prog.h"
#include "lib/stdio.h"
#include "lib/stdlib.h"
#include "../lib/string.h"

// ipc shared memory test program

void _start(int argc, char **args, int handle_count, handle_t *handles, handle_t root) {
   (void)handle_count;
   (void)handles;
   wm_override(WM_DRAW, NULL, -1);

   // child/client
   if(argc > 0 && strequ(args[0], "child")) {
      printf("child task\n");

      // create shared memory
      handle_t img1_file = openat(root, "bg2.bmp", FS_RIGHTS_R, 0);
      if(img1_file < 0) {
         printf("opening img1 failed\n");
         exit(1);
      }
      int img1_size = fsize(img1_file);
      handle_t shared = shared_create(img1_size);
      if(shared < 0) {
         printf("shared_create failed\n");
         exit(1);
      }
      printf("created shared mem handle %i\n", shared);
      uint8_t *shared_mem = map(shared, 0);
      if(!shared_mem) {
         printf("map failed\n");
         exit(1);
      }

      uint8_t *img1 = malloc(img1_size);
      if(read(img1_file, (char*)img1, img1_size) < 0) {
         printf("read failed\n");
         exit(1);
      }
      close(img1_file);

      bmp_draw(img1, 0, 0, 1, false);
      redraw();

      handle_t img2_file = openat(root, "bg16.bmp", FS_RIGHTS_R, 0);
      if(img2_file < 0) {
         printf("opening img2 failed");
         exit(1);
      }
      int img2_size = fsize(img2_file);
      uint8_t *img2 = malloc(img2_size);
      if(read(img2_file, (char*)img2, img2_size) < 0) {
         printf("read failed\n");
         exit(1);
      }
      close(img2_file);
      close(root);

      handle_t conn_h;
      int r = port_connect("/prog8", &conn_h);
      if(r < 0) {
         printf("couldn't connect to channel\n");
         exit(1);
      }
      msg_handle_t handles[] = {MSG_HANDLE(shared)};
      uint8_t cmd = 1; // 1 = redraw, 0 = quit
      msg_send_t send_msg = {.buffer = &cmd, .size = 1, .handle_count = 1, .handles = handles};
      uint8_t buf[1];
      msg_recv_t recv_msg = {.buffer_size = 1, .buffer = buf, .handle_count = 0};

      memcpy(shared_mem, img1, img1_size);

      // notify server
      r = msg_sync_send_obj(conn_h, &send_msg, &recv_msg);
      if(r < 0) {
         printf("send fail %i\n", r);
         exit(1);
      }

      printf("received %i\n", buf[0]);
      if(!buf[0]) {
         printf("server rejected shared mem\n");
         exit(0);
      }

      clear();
      bmp_draw(img2, 0, 0, 1, false);
      redraw();

      bool img = false;
      while(true) {
         if(img) {
            memcpy(shared_mem, img1, img1_size);
         } else {
            memcpy(shared_mem, img2, img2_size);
         }
         img = !img;
         sleep(1000);
         int r = msg_sync_send_obj(conn_h, &send_msg, &recv_msg);
         if(r < 0) {
            printf("send fail %i\n", r);
            break;
         }
         printf("received %i\n", buf[0]);
      }

      exit(0);
   }

   // parent/server
   handle_t img_dir = open("/bmp/", FS_RIGHTS_R, 0);
   if(img_dir < 0) {
      printf("opening img dir failed\n");
      exit(1);
   }

   handle_t port_h;
   int r = create_port("/prog8", false, &port_h);
   if(r < 0)
      exit(1);

   // launch child
   char *cpath = "/sys/prog8.elf";
   char *cargs[1] = { "child" };
   uint32_t flags = LAUNCH_PAUSED|LAUNCH_HANDLE;
   handle_t h;
   handle_t file_h = open(cpath, FS_RIGHTS_R, 0);
   if(file_h < 0)
      exit(1);
   msg_handle_t root_msg = {.handle = img_dir, .rights = FS_RIGHTS_R};
   api_launch_info_t info = {.h = file_h, .argc = 1, .args = cargs, .flags = flags, .handle_count = 0, .stdio_handles = STDIO_ALL_DEFAULT, .root = root_msg};
   launch_task_obj(info, &h);
   close(img_dir);
   close(file_h);
   hcontrol(h, PROCESS_CTRL_UNPAUSE, 0, NULL);
   hrelease(h);

   handle_t handle;
   msg_recv_t recv_msg = {.buffer_size = 0, .buffer = NULL, .handle_count = 1, .handles = &handle};

   while(true) {
      int r = msg_sync_receive_obj(port_h, &recv_msg);
      if(r < 0) {
         printf("receive fail %i\n", r);
         break;
      }
      if(recv_msg.handles_received == 0) {
         printf("no handles received\n");
         // reply so client isn't left blocked in its call
         uint8_t msg[1] = {0};
         msg_sync_reply(recv_msg.conn_h, recv_msg.call_uid, msg, 1);
         continue;
      }
      uint8_t *mem = map(handle, 0);
      bmp_draw(mem, 0, 0, 1, false);
      redraw();

      // reply to client
      uint8_t msg[1] = {1};
      r = msg_sync_reply(recv_msg.conn_h, recv_msg.call_uid, msg, 1);
      if(r < 0) {
         printf("reply fail %i\n", r);
         break;
      }
      msg_recv_t cmd_msg = {.buffer_size = 1, .buffer = msg, .handle_count = 0};
      while(true) {
         r = msg_sync_receive_obj(port_h, &cmd_msg);
         if(r < 0) {
            printf("receive fail %i\n", r);
            break;
         }
         if(r < 1 || !msg[0]) {
            // quit cmd (or empty msg)
            printf("received quit cmd\n");
            msg[0] = 0;
            msg_sync_reply(cmd_msg.conn_h, cmd_msg.call_uid, msg, 1); // don't leave client blocked in its call
            break;
         }
         // redraw cmd
         bmp_draw(mem, 0, 0, 1, false);
         redraw();
         r = msg_sync_reply(cmd_msg.conn_h, cmd_msg.call_uid, msg, 1);
         if(r < 0) {
            printf("reply fail %i\n", r);
            break;
         }
      }
   }

   exit(0);
}

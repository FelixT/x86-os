#ifndef API_FS_H
#define API_FS_H

#define MAX_PATH 256
#define FS_MAX_FILENAME 13 // 8+(dot)+3+(null terminator)

#define FS_TYPE_FILE 0
#define FS_TYPE_DIR 1
#define FS_TYPE_TERM 2
#define FS_TYPE_PIPE 3

#define FS_FLAG_TRUNCATE 1
#define FS_FLAG_APPEND 2
#define FS_FLAG_CREATE 4
#define FS_FLAG_PIPEWRITER 8

#define FS_RIGHTS_BASE (KOBJ_RIGHT_DUPLICATE|KOBJ_RIGHT_TRANSFER)
#define FS_RIGHTS_R (FS_RIGHTS_BASE|KOBJ_RIGHT_READ)
#define FS_RIGHTS_W (FS_RIGHTS_BASE|KOBJ_RIGHT_WRITE)
#define FS_RIGHTS_RW (FS_RIGHTS_R|KOBJ_RIGHT_WRITE)

typedef enum {
   FS_CTRL_SIZE, // returns file size
   FS_CTRL_TYPE,
   FS_CTRL_SEEK,
   FS_CTRL_TRUNCATE
} fs_ctrl_t;

typedef struct fs_seek_t {
   int offset;
   int type;
} fs_seek_t;

#endif

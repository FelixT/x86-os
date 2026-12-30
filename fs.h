#ifndef FS_H
#define FS_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "window_t.h"
#include "kobj.h"
#include "lib/api/fs.h"

typedef struct fs_file_data_t fs_file_data_t;

typedef struct fs_file_data_t {
    char filename[FS_MAX_FILENAME];
    uint32_t file_size;
    uint32_t first_cluster;
    uint32_t parent_dir_cluster; // first cluster of parent dir
    bool is_dir;
    int ref_count;

    fs_file_data_t *next; // open_files
} fs_file_data_t;

#define FS_PIPE_BUF_SIZE 2048

typedef struct fs_pipe_t {
    uint8_t buf[FS_PIPE_BUF_SIZE]; // ring buffer
    int read_pos;
    int write_pos;
    int size;
    int writer_count; // eof when this hits 0
    int ref_count;
    int read_waiting_task;
    int write_waiting_task;
    uint32_t read_waiting_uid;
    uint32_t write_waiting_uid;
    void *read_buf;
    size_t read_size;
    void *write_buf;
    size_t write_size;
} fs_pipe_t;

typedef struct fs_file_t {
    bool active;
    int flags;
    uint8_t type;
    int window_index; // terminal window for terms
    uint32_t window_uid;
    uint32_t current_pos;
    fs_file_data_t *data;
    fs_pipe_t *pipe;
} fs_file_t;

// simplified struct for listing directory contents
typedef struct fs_dir_entry_t {
    char filename[FS_MAX_FILENAME];
    int type;
    uint32_t file_size;
    bool hidden;
} fs_dir_entry_t;

// details needed for navigation - used to resolve paths relative to dir
typedef struct fs_dir_nav_t {
    uint32_t first_cluster; // 0 for root
} fs_dir_nav_t;

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

// returns
#define FS_EOF 0
#define FS_ERROR -1
#define FS_BLOCKING -2
#define FS_WRITE_WAIT -3

uint8_t *fs_read_file_kernel(char *path, int *size);
uint8_t *fs_read_handle_kernel(process_t *process, handle_t file_h, int *fsize, char *name_out, char *path_out);

kobj_handle_t fs_open(process_t *process, kobj_handle_t dir, char *path, uint32_t rights, uint32_t flags);
void fs_free(kobj_inst_t *inst);
void fs_close(fs_file_t *file);
bool fs_exists(char *path);
int fs_write(fs_file_t *file, uint8_t *buffer, uint32_t size, int task);
int fs_read(fs_file_t *file, void *buffer, size_t size, int task);
kobj_handle_t fs_open_root(process_t *process, uint32_t rights);
bool fs_mkdir(process_t *process, handle_t parent_dir_h, char *path);
bool fs_unlink(process_t *process, handle_t parent_dir_h, char *path);
bool fs_rmdir(process_t *process, handle_t parent_dir_h, char *path);
bool fs_rename(process_t *process, handle_t parent_dir_h, char *path, char *newname);
int fs_read_dir(process_t *process, handle_t parent_dir_h, char *path, int max, fs_dir_entry_t *entries);
int fs_filesize(fs_file_t *file);
int fs_seek(fs_file_t *file, int offset, int type);
bool fs_create_pipe(process_t *process, kobj_handle_t *read_end, kobj_handle_t *write_end);
bool fs_pipe_wake_reader(fs_pipe_t *pipe);
bool fs_pipe_wake_writer(fs_pipe_t *pipe);
int fs_truncate(fs_file_t *file, int size);
void fs_read_window_callback(gui_window_t *window, bool eof);
bool fs_control(kobj_ref_t *ref, process_t *process, int operation, uint32_t arg, uint32_t *out);
kobj_ref_t *fs_get_ref(process_t *process, handle_t h, uint32_t rights);

#endif
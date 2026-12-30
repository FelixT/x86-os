#include "fs.h"
#include "fat.h"
#include "memory.h"
#include "windowmgr.h"
#include "window.h"
#include "ksync.h"

// interface for interacting with fat16 fs and terminal as files

kmutex_t fs_mutex = {.owner = NULL, .waiters = NULL, .waiters_tail = NULL};

fs_file_data_t *open_files = NULL;

static fs_file_data_t *fs_find_open(int parent, fat_dir_t *entry) {
   bool is_dir = (entry->attributes & 0x10) != 0;
   fs_file_data_t *cur = open_files;
   while(cur) {
      if((entry->firstClusterNo != 0 || is_dir) && cur->is_dir == is_dir && cur->first_cluster == entry->firstClusterNo)
         return cur;
      if(!is_dir && (int)cur->parent_dir_cluster == parent && fat_entry_matches_filename(entry, cur->filename))
         return cur;
      cur = cur->next;
   }
   return NULL;
}

static void fs_add_to_open(fs_file_data_t *data) {
   fs_file_data_t *head = open_files;
   data->next = head;
   open_files = data;
}

static void fs_remove_from_open(fs_file_data_t *data) {
   data->ref_count--;
   if(data->ref_count > 0) return;

   // last ref, cleanup
   fs_file_data_t *prev = NULL;
   fs_file_data_t *cur = open_files;
   while(cur) {
      if(cur == data) {
         if(prev)
            prev->next = cur->next;
         if(open_files == cur)
            open_files = cur->next;
         kfree(data);
         return;
      }
      prev = cur;
      cur = cur->next;
   }
   kfree(data);
}

kobj_ref_t *fs_get_ref(process_t *process, handle_t h, uint32_t rights) {
   kobj_ref_t *ref = process_get_kobj_type(process, h, KOBJ_FILE);
   if(!ref || (ref->rights != (ref->rights|rights)))
      return NULL;
   return ref;
}

// get nav from handle
static bool fs_get_dir_nav(process_t *process, handle_t h, uint32_t rights, fs_dir_nav_t *nav, uint32_t *dir_rights) {
   kobj_ref_t *ref = fs_get_ref(process, h, rights);
   if(!ref) return false;
   fs_file_t *file = ref->inst->data;
   if(file->type != FS_TYPE_DIR) return false;
   nav->first_cluster = file->data->first_cluster;
   if(dir_rights) *dir_rights = ref->rights;
   return true;
}

// resolve nav+path into parentCluster+name
static bool fs_resolve_parent(fs_dir_nav_t *nav, char *path, int *parentCluster, char name[FS_MAX_FILENAME]) {
   char last[MAX_PATH];
   if(!strsplit_last(NULL, last, path, '/'))
      strcpy(last, path);
   if(strlen(last) == 0 || strlen(last) >= FS_MAX_FILENAME)
      return false;
   if(strequ(last, ".") || strequ(last, ".."))
      return false;

   fat_dir_t parent;
   if(!fat_parse_path_rel(nav->first_cluster, path, false, parentCluster, &parent))
      return false;
   if(!(parent.attributes & 0x10)) // parent isn't dir
      return false;

   strcpy(name, last);
   return true;
}

// read entire file
uint8_t *fs_read_file_kernel(char *path, int *size) {
   extern bool switching;
   if(switching) // may be called before tasks are init
      kmutex_lock(&fs_mutex);
   
   fat_dir_t entry;
   if(!fat_parse_path(path, true, &entry) || entry.attributes == 0x10) {
      if(switching)
         kmutex_unlock(&fs_mutex);
      return NULL; // not found
   }
   *size = entry.fileSize;
   uint8_t *content = fat_read_file(entry.firstClusterNo, entry.fileSize);

   if(switching)
      kmutex_unlock(&fs_mutex);

   return content;
}

// traverse up from the file to root to determine the full file path
static bool fs_find_file_path(fs_file_t *file, char filepath[MAX_PATH]) {
   char tmp[MAX_PATH], filename[FS_MAX_FILENAME];
   snprintf(filepath, MAX_PATH, "/%s", file->data->filename);

   int curCluster = file->data->parent_dir_cluster;
   while(curCluster) {
      strcpy(tmp, filepath);

      // find parent
      fat_dir_t up;
      if(!fat_find_in_dir(curCluster, "..", &up)) return false;
      if(!fat_find_dir_name(up.firstClusterNo, curCluster, filename)) return false;
      curCluster = up.firstClusterNo;
      if(snprintf(filepath, MAX_PATH, "/%s%s", filename, tmp) >= MAX_PATH - 1)
         return false;
   }
   return true;
}

uint8_t *fs_read_handle_kernel(process_t *process, handle_t file_h, int *fsize, char *name_out, char *path_out) {
   kobj_ref_t *ref = fs_get_ref(process, file_h, KOBJ_RIGHT_READ);
   if(!ref) return NULL;

   kobj_inst_t *inst = ref->inst;
   kobj_add_ref(inst); // fat can yield
   kmutex_lock(&fs_mutex);

   uint8_t *content = NULL;
   fs_file_t *file = inst->data;
   if(file->type == FS_TYPE_FILE && file->data) {
      content = fat_read_file(file->data->first_cluster, file->data->file_size);
      if(content) {
         if(fsize)
            *fsize = file->data->file_size;
         if(name_out)
            strcpy(name_out, file->data->filename);
         if(path_out && !fs_find_file_path(file, path_out)) {
            debug_printf("fs_read_handle_kernel: determining file path failed\n");
            kfree(content);
            content = NULL;
         }
      }
   }

   kmutex_unlock(&fs_mutex);
   kobj_release_ref(inst);
   return content;
}

static fs_file_t *fs_file_alloc(uint32_t flags) {
   fs_file_t *file = (fs_file_t*)kmalloc(sizeof(fs_file_t));
   if(!file) return NULL;
   file->flags = flags;
   file->window_index = -1;
   file->active = true;
   file->data = NULL;
   file->pipe = NULL;
   file->current_pos = 0;
   return file;
}

static fs_file_data_t *fs_file_data_alloc(char *filename, uint32_t parent_cluster, fat_dir_t *entry) {
   // check if already open
   fs_file_data_t *data = fs_find_open(parent_cluster, entry);
   if(data) {
      data->ref_count++;
      data->file_size = entry->fileSize; // update size (truncating on open)
      return data;
   }

   data = (fs_file_data_t*)kmalloc(sizeof(fs_file_data_t));
   if(!data) return NULL;

   strcpy(data->filename, filename);
   data->file_size = entry->fileSize;
   data->first_cluster = entry->firstClusterNo;
   data->parent_dir_cluster = parent_cluster;
   data->is_dir = (entry->attributes & 0x10) != 0;
   data->ref_count = 1;
   data->next = NULL;
   fs_add_to_open(data);
   return data;
}

static bool fs_filename_from_path(char *path, char filename[FS_MAX_FILENAME]) {
   char buf[MAX_PATH];
   if(!strsplit_last(NULL, buf, path, '/'))
      strcpy(buf, path);
   if(strlen(buf) >= FS_MAX_FILENAME)
      return false;
   strcpy(filename, buf);
   strtolower(filename);
   return true;
}

// todo: retire magic paths
static bool fs_is_term_path(char *path) {
   return strequ(path, "/dev/stdin") || strequ(path, "/dev/stdout") || strequ(path, "/dev/stderr");
}

static fs_file_t *fs_open_term(process_t *process, char *path, uint32_t *rights) {
   if(strequ(path, "/dev/stdin"))
      *rights = *rights & ~KOBJ_RIGHT_WRITE;
   else
      *rights = *rights & ~KOBJ_RIGHT_READ;
   fs_file_t *file = fs_file_alloc(0);
   if(!file) return NULL;
   file->type = FS_TYPE_TERM;
   file->window_index = process->window;
   file->window_uid = process->window >= 0 ? getWindow(process->window)->uid : 0;
   return file;
}

static fs_file_t *fs_open_locked(fs_dir_nav_t *parent, char *path, uint32_t flags) {
   // assumes lock already claimed & path is validated
   fs_file_t *file = fs_file_alloc(flags);
   if(!file) return NULL;

   char filename[FS_MAX_FILENAME];
   if(!fs_filename_from_path(path, filename)) {
      kfree(file);
      return NULL;
   }

   // find file
   fat_dir_t entry;
   int parent_cluster;
   if(!fat_parse_path_rel(parent->first_cluster, path, true, &parent_cluster, &entry)) {
      if(!(flags & FS_FLAG_CREATE) || parent_cluster < 0) { // parent<0 means walk failed
         kfree(file);
         return NULL;
      }
      // create new file
      debug_printf("FS: creating new file %s\n", filename);
      if(!fat_new_file(parent_cluster, filename, &entry)) {
         kfree(file);
         return NULL;
      }
   }

   file->type = entry.attributes & 0x10 ? FS_TYPE_DIR : FS_TYPE_FILE;

   // truncate at open
   if(file->type == FS_TYPE_FILE && (flags & FS_FLAG_TRUNCATE) && entry.fileSize > 0) {
      if(fat_resize_file(parent_cluster, filename, 0) < 0) {
         debug_printf("FS: failed to truncate %s\n", filename);
         kfree(file);
         return NULL;
      }
      entry.fileSize = 0;
   }

   fs_file_data_t *data = fs_file_data_alloc(filename, parent_cluster, &entry);
   if(!data) {
      kfree(file);
      return NULL;
   }
   file->data = data;

   return file;
}

// file teardown
void fs_free(kobj_inst_t *inst) {
   fs_close(inst->data);
}

// wrap opened file in a handle - closes on failure
static kobj_handle_t fs_file_handle(process_t *process, fs_file_t *file, uint32_t rights) {
   kobj_inst_t *inst = create_kobj_inst(KOBJ_FILE, file);
   if(!inst) {
      fs_close(file);
      return -1;
   }
   kobj_handle_t h = process_acquire_kobj(process, inst, rights);
   if(h < 0) free_kobj_inst(inst); // fs_free closes file
   return h;
}

kobj_handle_t fs_open(process_t *process, kobj_handle_t parent_dir_h, char *path, uint32_t rights, uint32_t flags) {
   if(!path || strlen(path) == 0 || strlen(path) >= MAX_PATH)
      return -1;
   if(!(rights & (KOBJ_RIGHT_READ|KOBJ_RIGHT_WRITE)))
      return -1; // invalid rights
   if((flags & FS_FLAG_TRUNCATE) && !(rights & KOBJ_RIGHT_WRITE))
      return -1; // truncate without write is invalid

   // terms handled separately
   if(fs_is_term_path(path)) {
      fs_file_t *file = fs_open_term(process, path, &rights);
      if(!file) return -1;
      return fs_file_handle(process, file, rights);
   }

   uint32_t needed_rights = KOBJ_RIGHT_READ;
   if((rights & KOBJ_RIGHT_WRITE) || (flags & FS_FLAG_CREATE))
      needed_rights |= KOBJ_RIGHT_WRITE;

   fs_dir_nav_t nav;
   uint32_t dir_rights;
   if(!fs_get_dir_nav(process, parent_dir_h, needed_rights, &nav, &dir_rights))
      return -1;
   rights &= dir_rights;
   kmutex_lock(&fs_mutex);
   fs_file_t *file = fs_open_locked(&nav, path, flags);
   kmutex_unlock(&fs_mutex);
   if(!file) return -1;

   return fs_file_handle(process, file, rights);
}

// open real root (/) handle for process
kobj_handle_t fs_open_root(process_t *process, uint32_t rights) {
   fs_dir_nav_t nav = {.first_cluster = 0};
   kmutex_lock(&fs_mutex);
   fs_file_t *file = fs_open_locked(&nav, "/", 0);
   kmutex_unlock(&fs_mutex);
   if(!file) return -1;
   return fs_file_handle(process, file, rights);
}

bool fs_exists(char *path) {
   if(path == NULL || strlen(path) == 0 || strlen(path) >= MAX_PATH) return false;
   kmutex_lock(&fs_mutex);
   fat_dir_t entry;
   bool exists = fat_parse_path(path, true, &entry);
   kmutex_unlock(&fs_mutex);
   return exists;
}

void fs_close(fs_file_t *file) {
   if(file->data)
      fs_remove_from_open(file->data);
   if(file->pipe) {
      if(file->flags & FS_FLAG_PIPEWRITER)
         file->pipe->writer_count--;
      if(file->pipe->read_waiting_task != -1) {
         task_state_t *task = &gettasks()[file->pipe->read_waiting_task];
         if(task->enabled && task->task_uid == file->pipe->read_waiting_uid) {
            task_resume(task);
            task->registers.ebx = FS_EOF;
         }
         file->pipe->read_waiting_task = -1;
      }
      if(file->pipe->write_waiting_task != -1) {
         task_state_t *task = &gettasks()[file->pipe->write_waiting_task];
         if(task->enabled && task->task_uid == file->pipe->write_waiting_uid) {
            task_resume(task);
            task->registers.ebx = FS_EOF;
         }
         file->pipe->write_waiting_task = -1;
         file->pipe->write_buf = NULL;
         file->pipe->write_size = 0;
      }
      if(file->pipe->ref_count > 0)
         file->pipe->ref_count--;
      if(file->pipe->ref_count == 0)
         kfree(file->pipe);
   }
   kfree(file);
}

static fs_dir_entry_t fs_get_dir_entry(fat_dir_t *item) {
   fs_dir_entry_t entry;
   fat_to_fs_filename(item, entry.filename);
   entry.type = (item->attributes & 0x10) ? FS_TYPE_DIR : FS_TYPE_FILE;
   entry.file_size = item->fileSize;
   entry.hidden = (item->attributes & 0x02) || (item->attributes & 0x08); // 'hidden' and 'volume' entries
   return entry;
}

static int fs_read_dir_locked(process_t *process, fs_dir_nav_t *nav, char *path, int max, fs_dir_entry_t *entries) {
   // empty path or "/" resolves to the nav dir itself
   fat_dir_t dir;
   if(!fat_parse_path_rel(nav->first_cluster, path, true, NULL, &dir))
      return -1; // not found
   if(!(dir.attributes & 0x10))
      return 0; // not a dir
   uint16_t cluster = dir.firstClusterNo;

   uint32_t bytes;
   fat_dir_t *items = fat_read_dir(cluster, &bytes);
   if(!items) {
      debug_printf("FS: failed reading directory '%s'\n", path);
      return -1;
   }

   int total = 0;
   int slots = bytes / sizeof(fat_dir_t);
   for(int i = 0; i < slots; i++) {
      if(items[i].filename[0] == 0) break; // end of directory
      if(items[i].filename[0] == 0xE5) continue; // deleted entry
      if(total < max) {
         fs_dir_entry_t entry = fs_get_dir_entry(&items[i]);
         if(copy_to_process(process, &entries[total], &entry, sizeof(entry)) != sizeof(entry)) {
            total = -1; // bad buffer
            break;
         }
      }
      total++;
   }

   kfree(items);
   return total;
}

// returns total entries in directory or -1 for error
int fs_read_dir(process_t *process, handle_t parent_dir_h, char *path, int max, fs_dir_entry_t *entries) {
   if(path == NULL || strlen(path) >= MAX_PATH || max < 0) return -1;
   fs_dir_nav_t nav;
   if(!fs_get_dir_nav(process, parent_dir_h, KOBJ_RIGHT_READ, &nav, NULL))
      return -1;
   kmutex_lock(&fs_mutex);
   int result = fs_read_dir_locked(process, &nav, path, max, entries);
   kmutex_unlock(&fs_mutex);
   return result;
}

bool fs_mkdir(process_t *process, handle_t parent_dir_h, char *path) {
   if(path == NULL || strlen(path) == 0 || strlen(path) >= MAX_PATH) {
      debug_printf("FS: invalid dir path\n");
      return false;
   }

   fs_dir_nav_t nav;
   if(!fs_get_dir_nav(process, parent_dir_h, KOBJ_RIGHT_WRITE, &nav, NULL))
      return false;

   debug_printf("FS: creating new dir '%s'\n", path);
   kmutex_lock(&fs_mutex);
   int parent;
   char name[FS_MAX_FILENAME];
   bool success = fs_resolve_parent(&nav, path, &parent, name)
               && fat_new_dir(parent, name);
   kmutex_unlock(&fs_mutex);
   return success;
}

// copy up to max bytes from pipe ring buffer into task (reader)
static size_t fs_pipe_drain(fs_pipe_t *pipe, int task, void *dest, size_t max) {
   size_t read = 0;
   // handle wrap - read in continuous chunks validated by copy_to_task
   while(read < max && pipe->size > 0) {
      size_t run = FS_PIPE_BUF_SIZE - pipe->read_pos; // contiguous bytes until the ring wraps
      size_t chunk = max - read;
      if(chunk > run) chunk = run;
      if(chunk > (size_t)pipe->size) chunk = pipe->size;
      int written = copy_to_task(task, (uint8_t*)dest + read, &pipe->buf[pipe->read_pos], chunk);
      if(written < 0)
         break; // bad/unmapped user buffer
      pipe->read_pos = (pipe->read_pos + written) % FS_PIPE_BUF_SIZE;
      pipe->size -= written;
      read += written;
      if((size_t)written < chunk)
         break; // ran out of mapping mid chunk
   }
   return read;
}

// copy up to max bytes from task (writer) buffer into pipe ring buffer
static size_t fs_pipe_fill(fs_pipe_t *pipe, int task, void *src, size_t max) {
   // write in continuous chunks validated in copy_from_task
   size_t written = 0;
   while(written < max && pipe->size < FS_PIPE_BUF_SIZE) {
      size_t run = FS_PIPE_BUF_SIZE - pipe->write_pos;
      size_t space = FS_PIPE_BUF_SIZE - pipe->size;
      size_t chunk = max - written;
      if(chunk > run) chunk = run;
      if(chunk > space) chunk = space;
      int read = copy_from_task(task, &pipe->buf[pipe->write_pos], (uint8_t*)src + written, chunk);
      if(read < 0)
         break; // bad/unmapped user buffer
      pipe->write_pos = (pipe->write_pos + read) % FS_PIPE_BUF_SIZE;
      pipe->size += read;
      written += read;
      if((size_t)read < chunk)
         break; // ran out of mapping mid chunk
   }
   return written;
}

// task -1 for kernel, e.g. in process_write_to_window
int fs_write(fs_file_t *file, uint8_t *buffer, uint32_t size, int task) {
   if(file->type == FS_TYPE_TERM) {
      if(get_window_checked(file->window_index, file->window_uid)) {
         window_writestrn((char*)buffer, size, 0, file->window_index);
         return size;
      } else {
         debug_printf("FS: error writing to window %i\n", file->window_index);
         return FS_ERROR;
      }
   }
   
   if(file->type == FS_TYPE_FILE) {
      // write to file
      kmutex_lock(&fs_mutex);
      uint32_t pos = file->current_pos;
      if(file->flags & FS_FLAG_APPEND)
         pos = file->data->file_size;

      int written = fat_write_file_at(file->data->parent_dir_cluster, file->data->filename, buffer, pos, size, task);
      if(written > 0) {
         file->current_pos = pos + written;
         if(file->current_pos > file->data->file_size)
            file->data->file_size = file->current_pos;
      }
      kmutex_unlock(&fs_mutex);

      if(written < 0) {
         debug_printf("FS: error writing to file %s\n", file->data->filename);
         return FS_ERROR;
      }
      return written;
   }
   
   if(file->type == FS_TYPE_PIPE) {
      fs_pipe_t *pipe = file->pipe;
      if(!pipe) {
         debug_printf("api_write: pipe not active\n");
         return FS_ERROR;
      }

      if(pipe->size == FS_PIPE_BUF_SIZE) {
         if(task < 0)
            return FS_ERROR; // kernel writes can't wait, drop write
         pipe->write_waiting_task = task;
         pipe->write_waiting_uid = gettasks()[task].task_uid;
         return FS_WRITE_WAIT;
      }

      size_t written = fs_pipe_fill(pipe, task, buffer, size);
      if(written == 0 && size > 0)
         return FS_ERROR; // invalid/unmapped buffer

      return (int)written;
   }

   if(file->type == FS_TYPE_DIR) {
      debug_printf("FS: cannot write to directory %s\n", file->data->filename);
      return FS_ERROR;
   }

   debug_printf("FS: invalid file type for writing %s\n", file->data->filename);
   return FS_ERROR;
}

// notify window->read_task of read
void fs_read_window_callback(gui_window_t *window, bool eof) {
   char *user_buffer = window->read_buffer;
   int read_task = window->read_task;
   window->read_task = -1;

   task_state_t *task = &gettasks()[read_task];
   if(!task->enabled || task->task_uid != window->read_task_uid) {
      debug_printf("read: task %i not enabled or crashed\n", read_task);
      return;
   }
   if(!task->paused || task->pause_reason != PAUSE_READ) {
      debug_printf("read: task %i isn't waiting on read\n", read_task);
      return;
   }
   if(eof) {
      task->registers.ebx = FS_EOF;
   } else {
      int buf_size = window->text_index+1;
      char buffer[TEXT_BUFFER_LENGTH+1];
      strcpy_fixed(buffer, window->text_buffer, buf_size-1);
      buffer[buf_size-1] = '\0';
      int copy = buf_size;
      if(window->read_size < copy)
         copy = window->read_size;
      copy = copy_to_task(task->task_id, user_buffer, buffer, copy);

      task->registers.ebx = copy==buf_size?buf_size-1:copy;
   }
   task_resume(task);
   wm_event_defer_yield(task->task_id);
}

int fs_read(fs_file_t *file, void *buffer, size_t size, int task) {
   if(file->type == FS_TYPE_TERM) {
      gui_window_t *window = get_window_checked(file->window_index, file->window_uid);
      if(!window) {
         debug_printf("FS: error reading from window %i\n", file->window_index);
         return FS_ERROR;
      }

      // note: only one task can read from a windows stdin at a time as these get overwritten
      window->read_buffer = buffer;
      window->read_size = size;
      window->read_task = task;
      window->read_task_uid = gettasks()[task].task_uid;
      return FS_BLOCKING;
   }

   if(file->type == FS_TYPE_DIR) {
      debug_printf("FS: cannot read from directory %s\n", file->data->filename);
      return FS_ERROR;
   }

   if(file->type == FS_TYPE_PIPE) {
      fs_pipe_t *pipe = file->pipe;
      if(!pipe) {
         debug_printf("FS: pipe not active\n");
         return FS_ERROR;
      }
      size_t read = fs_pipe_drain(pipe, task, buffer, size);
      if(read > 0) {
         return read;
      } else if(pipe->size > 0 && size > 0) {
         return FS_ERROR; // invalid/unmapped buffer
      } else if(pipe->writer_count == 0) {
         return FS_EOF;
      } else {
         // wait for data
         pipe->read_waiting_task = task;
         pipe->read_waiting_uid = gettasks()[task].task_uid;
         return FS_BLOCKING;
      }
   }

   // read from file
   kmutex_lock(&fs_mutex);

   if(file->type == FS_TYPE_FILE) {
      if(file->current_pos >= file->data->file_size) {
         kmutex_unlock(&fs_mutex);
         return FS_EOF;
      }
   } else {
      debug_printf("FS: cannot read from directory %s\n", file->data->filename);
      kmutex_unlock(&fs_mutex);
      return FS_ERROR;
   }

   if((int)size < 0)
      size = file->data->file_size;
   if(file->current_pos + size > file->data->file_size)
      size = file->data->file_size - file->current_pos;
   if(size == 0) {
      kmutex_unlock(&fs_mutex);
      return FS_EOF;
   }

   int read = fat_read_file_user(file->data->first_cluster, buffer, file->current_pos, size, task);
   int r = read;
   if(read >= 0) {
      file->current_pos += read;
   } else {
      debug_printf("FS: reading %s failed\n", file->data->filename);
      r = FS_ERROR;
   }
   
   kmutex_unlock(&fs_mutex);
   return r;
}

int fs_truncate(fs_file_t *file, int size) {
   if(!file->data) return FS_ERROR;
   if(file->type != FS_TYPE_FILE) {
      debug_printf("FS: cannot truncate non-file %s\n", file->data->filename);
      return FS_ERROR;
   }
   if(size < 0 || (uint32_t)size > fat_max_file_size()) {
      debug_printf("FS: invalid truncate size %i\n", size);
      return FS_ERROR;
   }
   kmutex_lock(&fs_mutex);
   if(fat_resize_file(file->data->parent_dir_cluster, file->data->filename, (uint32_t)size) < 0) {
      debug_printf("FS: failed to truncate %s\n", file->data->filename);
      kmutex_unlock(&fs_mutex);
      return FS_ERROR;
   }
   file->data->file_size = size;
   if(file->current_pos > (uint32_t)size)
      file->current_pos = size;
   kmutex_unlock(&fs_mutex);
   return 0;
}

bool fs_unlink(process_t *process, handle_t parent_dir_h, char *path) {
   if(path == NULL || strlen(path) == 0 || strlen(path) >= MAX_PATH) return false;

   fs_dir_nav_t nav;
   if(!fs_get_dir_nav(process, parent_dir_h, KOBJ_RIGHT_WRITE, &nav, NULL))
      return false;

   kmutex_lock(&fs_mutex);
   int parent;
   char name[FS_MAX_FILENAME];
   fat_dir_t entry;
   bool success = fs_resolve_parent(&nav, path, &parent, name)
               && fat_find_in_dir(parent, name, &entry)
               && !fs_find_open(parent, &entry)
               && fat_delete_entry(parent, entry, name, false);
   kmutex_unlock(&fs_mutex);
   return success;
}

bool fs_rmdir(process_t *process, handle_t parent_dir_h, char *path) {
   if(path == NULL || strlen(path) == 0 || strlen(path) >= MAX_PATH) return false;

   fs_dir_nav_t nav;
   if(!fs_get_dir_nav(process, parent_dir_h, KOBJ_RIGHT_WRITE, &nav, NULL))
      return false;

   kmutex_lock(&fs_mutex);
   int parent;
   char name[FS_MAX_FILENAME];
   fat_dir_t entry;
   bool success = fs_resolve_parent(&nav, path, &parent, name)
               && fat_find_in_dir(parent, name, &entry)
               && !fs_find_open(parent, &entry)
               && fat_delete_entry(parent, entry, name, true);
   kmutex_unlock(&fs_mutex);
   return success;
}

static void fs_rename_open(int parent, fat_dir_t *old_entry, char *newname) {
   for(fs_file_data_t *cur = open_files; cur; cur = cur->next) {
      if((int)cur->parent_dir_cluster == parent
         && fat_entry_matches_filename(old_entry, cur->filename))
         strcpy(cur->filename, newname);
   }
}

bool fs_rename(process_t *process, handle_t parent_dir_h, char *path, char *newname) {
   if(path == NULL || strlen(path) == 0 || strlen(path) >= MAX_PATH) return false;
   if(strlen(newname) == 0 || strlen(newname) >= FS_MAX_FILENAME) {
      debug_printf("FS: invalid new name '%s'\n", newname);
      return false;
   }

   fs_dir_nav_t nav;
   if(!fs_get_dir_nav(process, parent_dir_h, KOBJ_RIGHT_WRITE, &nav, NULL))
      return false;

   strtolower(newname);

   kmutex_lock(&fs_mutex);
   int parent;
   char name[FS_MAX_FILENAME];
   fat_dir_t entry;
   bool success = fs_resolve_parent(&nav, path, &parent, name)
               && fat_find_in_dir(parent, name, &entry)
               && fat_rename(parent, name, newname);
   if(success)
      fs_rename_open(parent, &entry, newname);
   kmutex_unlock(&fs_mutex);
   return success;
}

int fs_filesize(fs_file_t *file) {
   if(!file->data) return 0;
   return file->data->file_size;
}

int fs_seek(fs_file_t *file, int offset, int type) {
   if(file->type != FS_TYPE_FILE || !file->data) {
      debug_printf("FS: cannot seek on non-file\n");
      return -1;
   }

   int size = file->data->file_size;
   int base;
   if(type == SEEK_SET)
      base = 0;
   else if(type == SEEK_CUR)
      base = file->current_pos;
   else if(type == SEEK_END)
      base = size;
   else
      return -1;

   if(offset > 0 && base > 0x7FFFFFFF - offset)
      return -1; // would overflow

   int pos = base + offset;
   if(pos < 0)
      return -1; // can't seek before start of file
   if(pos > size)
      pos = size; // clamp to end

   file->current_pos = pos;
   return pos;
}

bool fs_create_pipe(process_t *process, kobj_handle_t *read_end, kobj_handle_t *write_end) {
   fs_pipe_t *pipe = (fs_pipe_t*)kmalloc(sizeof(fs_pipe_t));
   if(!pipe) return false;
   memset(pipe, 0, sizeof(fs_pipe_t));
   pipe->read_waiting_task = -1;
   pipe->write_waiting_task = -1;
   pipe->writer_count = 1;
   pipe->ref_count = 2;

   fs_file_t *read_file = fs_file_alloc(0);
   if(!read_file) {
      kfree(pipe);
      return false;
   }
   read_file->type = FS_TYPE_PIPE;
   read_file->pipe = pipe;

   fs_file_t *write_file = fs_file_alloc(FS_FLAG_PIPEWRITER);
   if(!write_file) {
      kfree(pipe);
      kfree(read_file);
      return false;
   }
   write_file->type = FS_TYPE_PIPE;
   write_file->pipe = pipe;

   kobj_handle_t read_h = fs_file_handle(process, read_file, FS_RIGHTS_R);
   if(read_h < 0) {
      fs_close(write_file);
      return false;
   }

   kobj_handle_t write_h = fs_file_handle(process, write_file, FS_RIGHTS_W);
   if(write_h < 0) {
      process_release_kobj(process, read_h);
      return false;
   }

   *read_end = read_h;
   *write_end = write_h;
   return true;
}

bool fs_pipe_wake_reader(fs_pipe_t *pipe) {
   int reader_task = pipe->read_waiting_task;
   if(reader_task < 0) return false;
   task_state_t *task = &gettasks()[reader_task];
   if(!task->enabled || task->task_uid != pipe->read_waiting_uid) {
      pipe->read_waiting_task = -1;
      return false;
   }
   uint8_t *rbuf = (uint8_t*)pipe->read_buf;
   size_t rsize = pipe->read_size;
   if(rbuf) {
      // read from pipe
      size_t n = fs_pipe_drain(pipe, reader_task, rbuf, rsize);
      task->registers.ebx = (int)n;
   } else {
      task->registers.ebx = FS_ERROR;
   }
   task_resume(task);
   pipe->read_waiting_task = -1;
   return true;
}

bool fs_pipe_wake_writer(fs_pipe_t *pipe) {
   int writer_task = pipe->write_waiting_task;
   if(writer_task < 0) return false;
   task_state_t *task = &gettasks()[writer_task];
   if(!task->enabled || task->task_uid != pipe->write_waiting_uid) {
      pipe->write_waiting_task = -1;
      return false;
   }
   uint8_t *wbuf = (uint8_t*)pipe->write_buf;
   size_t wsize = pipe->write_size;
   if(wbuf) {
      // write into pipe
      size_t n = fs_pipe_fill(pipe, writer_task, wbuf, wsize);
      task->registers.ebx = (int)n;
   } else {
      task->registers.ebx = FS_ERROR;
   }
   task_resume(task);
   pipe->write_waiting_task = -1;
   return true;
}

bool fs_control(kobj_ref_t *ref, process_t *process, int operation, uint32_t arg, uint32_t *out) {
   fs_file_t *file = ref->inst->data;

   switch(operation) {
      case FS_CTRL_TYPE:
         *out = file->type;
         return true;
      case FS_CTRL_SIZE:
         if(!(ref->rights & (KOBJ_RIGHT_READ|KOBJ_RIGHT_WRITE))) return false;
         *out = fs_filesize(file);
         return true;
      case FS_CTRL_SEEK:
         if(!(ref->rights & (KOBJ_RIGHT_READ|KOBJ_RIGHT_WRITE))) return false;
         fs_seek_t *args = (fs_seek_t *)arg;
         if(!task_validate_mem(process, args, sizeof(fs_seek_t), false))
            return false;
         *out = fs_seek(file, args->offset, args->type);
         return true;
      case FS_CTRL_TRUNCATE:
         if(!(ref->rights & KOBJ_RIGHT_WRITE)) return false;
         kobj_inst_t *inst = ref->inst;
         kobj_add_ref(inst);
         bool success = fs_truncate(file, arg) == 0;
         kobj_release_ref(inst);
         return success;
   }

   return false;
}

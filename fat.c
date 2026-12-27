// fat16 driver
// https://wiki.osdev.org/FAT16
// https://en.wikipedia.org/wiki/Design_of_the_FAT_file_system
// http://www.c-jump.com/CIS24/Slides/FAT/FAT.html

#include "fat.h"
#include "lib/string.h"
#include "windowmgr.h"
#include "events.h"
#include "hd.h"

// 8.3 directory structure

uint32_t baseAddr = 512000;

fat_bpb_t *fat_bpb = NULL;
uint8_t *fat_table = NULL; // cache
uint8_t *root_dir = NULL; // cache
bool *dirty_clusters = NULL; // clusterNo->bool map of which fat table entries are dirty
fat_ebr_t *fat_ebr;
uint32_t noSectors;
uint32_t noClusters;
uint32_t rootSize;
uint32_t rootSector;
uint32_t firstDataSector;
uint32_t tableSize;

bool fat_get_info() {
   // get drive formatting info
   uint32_t infoSize = sizeof(fat_bpb_t) + sizeof(fat_ebr_t);

   uint8_t *buf = hd_reada(baseAddr, infoSize, 0);
   if(!buf) {
      debug_printf("fat_get_info: read failed\n");
      return false;
   }

   fat_bpb_t *bpb = (fat_bpb_t*)(&buf[0]);

   if(bpb->bytesPerSector == 0 || bpb->sectorsPerCluster == 0 || bpb->noTables == 0 || bpb->sectorsPerFat == 0) {
      debug_printf("fat_get_info: invalid bpb\n");
      kfree(buf);
      return false;
   }

   uint32_t sectors = (bpb->noSectors == 0) ? bpb->largeNoSectors : bpb->noSectors;
   uint32_t root = ((bpb->noRootEntries * 32) + (bpb->bytesPerSector - 1)) / bpb->bytesPerSector; // in sectors
   uint32_t rootSect = bpb->noReservedSectors + bpb->noTables * bpb->sectorsPerFat;
   uint32_t firstData = rootSect + root;

   if(sectors <= firstData) {
      debug_printf("fat_get_info: volume too small, %u sectors\n", sectors);
      kfree(buf);
      return false;
   }

   uint32_t clusters = (sectors - firstData)/bpb->sectorsPerCluster + 2;
   uint32_t fatEntries = (bpb->sectorsPerFat * bpb->bytesPerSector) / sizeof(uint16_t);
   if(clusters > fatEntries) {
      debug_printf("fat_get_info: clamping %u clusters to fat capacity %u\n", clusters, fatEntries);
      clusters = fatEntries;
   }

   kfree(fat_bpb);
   fat_bpb = bpb;
   fat_ebr = (fat_ebr_t*)(&buf[sizeof(fat_bpb_t)]); // immediately after bpb
   noSectors = sectors;
   rootSize = root;
   rootSector = rootSect;
   firstDataSector = firstData;
   noClusters = clusters;

   debug_printf("%u clusters %u sectors\n", noClusters, noSectors);
   return true;
}

// todo: fully validate
static bool fat_format_filename(char *filename, char out[11]) {
   if(strlen(filename) > 12) return false;
   if(strchr(filename, '/') || strchr(filename, ' ')) return false;
   if(strchr(filename, '.') != strrchr(filename, '.')) return false;
   memset(out, ' ', 11);
   char name[13], ext[13];
   strsplit(name, ext, filename, '.');
   if(strlen(name) > 8 || strlen(ext) > 3) return false;
   if(strlen(name) == 0) return false;
   strtoupper(name);
   strtoupper(ext);
   memcpy(out, name, strlen(name));
   memcpy(out+8, ext, strlen(ext));
   return true;
}

void fat_to_fs_filename(fat_dir_t *item, char out[FS_MAX_FILENAME]) {
   char fileName[9];
   char extension[4];
   strcpy_fixed((char*)fileName, (char*)item->filename, 8);
   strcpy_fixed(extension, (char*)item->filename+8, 3);
   strsplit(fileName, NULL, (char*)fileName, ' '); // null terminate at first space
   strsplit(extension, NULL, (char*)extension, ' '); // null terminate at first space
   strtolower(fileName);
   strtolower(extension);
   if(extension[0] != '\0')
      snprintf(out, FS_MAX_FILENAME, "%s.%s", fileName, extension);
   else
      snprintf(out, FS_MAX_FILENAME, "%s", fileName);
}

static bool fat_entry_matches_filename(fat_dir_t *fat_dir, char *filename) {   
   char fmt_filename[11];
   if(!fat_format_filename(filename, fmt_filename))
      return false;
   return memcmp(fmt_filename, fat_dir->filename, 11) == 0;
}

bool fat_setup() {
   if(!fat_get_info())
      return false;
   uint32_t newTableSize = fat_bpb->sectorsPerFat * fat_bpb->bytesPerSector;
   uint32_t fatTableAddr = baseAddr + fat_bpb->noReservedSectors * fat_bpb->bytesPerSector;
   uint8_t *fat_table_buffer = hd_reada(fatTableAddr, newTableSize, 0);
   if(!fat_table_buffer)
      return false;
   bool *dirty_clusters_new = kmalloc(sizeof(bool) * newTableSize/sizeof(uint16_t));
   if(!dirty_clusters_new) {
      kfree(fat_table_buffer);
      return false;
   }
   uint32_t rootDirAddr = rootSector*fat_bpb->bytesPerSector + baseAddr;
   uint8_t *root_dir_buffer = hd_reada(rootDirAddr, sizeof(fat_dir_t) * fat_bpb->noRootEntries, 0);
   if(!root_dir_buffer) {
      kfree(fat_table_buffer);
      kfree(dirty_clusters_new);
      return false;
   }

   for(int i = 0; i < (int)(newTableSize/sizeof(uint16_t)); i++)
      dirty_clusters_new[i] = false;
   if(fat_table)
      kfree(fat_table);
   if(root_dir)
      kfree(root_dir);
   if(dirty_clusters)
      kfree(dirty_clusters);
   fat_table = fat_table_buffer;
   root_dir = root_dir_buffer;
   tableSize = newTableSize;
   dirty_clusters = dirty_clusters_new;
   return true;
}

uint32_t fat_table_addr(int table) {
   uint32_t fatTableAddr = baseAddr + fat_bpb->noReservedSectors * fat_bpb->bytesPerSector;
   return fatTableAddr + table * fat_bpb->sectorsPerFat * fat_bpb->bytesPerSector;
}

static bool fat_valid_cluster(uint16_t cluster) {
   // EOF, bad cluster, out of bounds
   if(cluster >= 0xFFF8 || cluster == 0xFFF7 || cluster < 2 || cluster >= noClusters)
      return false;
   return true;
}

bool fat_table_update_cluster(uint32_t clusterNo, uint16_t value) {
   if(clusterNo >= noClusters || clusterNo >= tableSize/sizeof(uint16_t)) return false;
   dirty_clusters[clusterNo] = true;
   ((uint16_t*)fat_table)[clusterNo] = value;
   return true;
}

static bool fat_table_flush_write(uint32_t firstSector, uint32_t count) {
   uint32_t byteOffset = firstSector * ATA_SECTOR_SIZE;
   uint32_t size = count * ATA_SECTOR_SIZE;
   bool ok = true;
   for(int i = 0; i < fat_bpb->noTables; i++) {
      if(!hd_write(fat_table_addr(i) + byteOffset, size, &fat_table[byteOffset], 0)) {
         debug_printf("FAT error: failed writing sectors %u-%u to fat table %i\n", firstSector, firstSector + count - 1, i);
         ok = false;
      }
   }
   return ok;
}

bool fat_table_flush_cache(uint32_t start, uint32_t end) {
   uint32_t entries = tableSize / sizeof(uint16_t);
   if(start >= entries) return true;
   if(end >= entries) end = entries - 1;

   uint32_t perSector = ATA_SECTOR_SIZE / sizeof(uint16_t);
   uint32_t runStart = 0; // coalesce continuous sectors
   uint32_t runLen = 0;
   bool ok = true;

   for(uint32_t sector = start/perSector; sector <= end/perSector; sector++) {
      bool sectorDirty = false;
      uint32_t to = (sector + 1) * perSector;
      if(to > entries) to = entries;
      for(uint32_t c = sector * perSector; c < to; c++) {
         if(dirty_clusters[c]) {
            sectorDirty = true;
            dirty_clusters[c] = false;
         }
      }

      if(sectorDirty) {
         if(runLen == 0) runStart = sector;
         runLen++;
      } else if(runLen > 0) {
         ok &= fat_table_flush_write(runStart, runLen);
         runLen = 0;
      }
   }
   if(runLen > 0) ok &= fat_table_flush_write(runStart, runLen);
   return ok;
}

bool fat_table_flush_cache_all() {
   return fat_table_flush_cache(0, tableSize/sizeof(uint16_t)-1);
}

// number of unallocated clusters in the cached table
static uint32_t fat_free_clusters() {
   uint32_t count = 0;
   for(uint32_t i = 2; i < noClusters; i++)
      if(((uint16_t*)fat_table)[i] == 0) count++;
   return count;
}

uint32_t fat_max_file_size() {
   if(noClusters < 3) return 0;
   return (noClusters - 2) * (fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector);
}

// undo partial chain extension
void fat_unwind_chain(uint16_t lastCluster, uint16_t origTail) {
   if(!fat_valid_cluster(lastCluster)) return;

   uint16_t cur = ((uint16_t*)fat_table)[lastCluster];
   if(cur == origTail)
      return; // nothing linked on yet, chain is untouched

   if(!fat_table_update_cluster(lastCluster, origTail)) // restore end of original chain
      debug_printf("FAT error: unwind failed restoring cluster %u\n", lastCluster);

   // free every cluster linked on after it
   while(fat_valid_cluster(cur)) {
      uint16_t next = ((uint16_t*)fat_table)[cur];
      if(!fat_table_update_cluster(cur, 0))
         debug_printf("FAT error: unwind failed freeing cluster %u\n", cur);
      cur = next;
   }
}

// generic helper for reading dir - handles cached root
static uint8_t *fat_dir_acquire(uint16_t clusterNo, uint32_t *dirAddr, uint32_t *bufSize) {
   if(clusterNo == 0) {
      *dirAddr = baseAddr + rootSector*fat_bpb->bytesPerSector;
      *bufSize = sizeof(fat_dir_t)*fat_bpb->noRootEntries;
      return root_dir;
   }
   if(!fat_valid_cluster(clusterNo)) {
      debug_printf("fat_dir_acquire: bad cluster %u\n", clusterNo);
      return NULL;
   }
   uint32_t sector = ((clusterNo - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
   *dirAddr = baseAddr + sector*fat_bpb->bytesPerSector;
   *bufSize = fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector;
   return hd_reada(*dirAddr, *bufSize, 0);
}

static void fat_dir_release(uint8_t *dirBuf) {
   if(dirBuf && dirBuf != root_dir)
      kfree(dirBuf);
}

static bool fat_dir_write_entry(uint8_t *dirBuf, uint32_t dirAddr, int i, fat_dir_t *entry) {
   uint32_t off = i * sizeof(fat_dir_t);
   fat_dir_t old = *(fat_dir_t*)(dirBuf + off);
   memcpy_fast(dirBuf + off, entry, sizeof(fat_dir_t));
   // entries are guaranteed to never span two sectors
   uint32_t sectorOff = off - off % ATA_SECTOR_SIZE;
   if(hd_write(dirAddr + sectorOff, ATA_SECTOR_SIZE, dirBuf + sectorOff, 0))
      return true;
   memcpy_fast(dirBuf + off, &old, sizeof(fat_dir_t));
   return false;
}

// read into new buffer (ie copy cached dirs)
fat_dir_t *fat_read_dir(uint16_t clusterNo, uint32_t *bytes) {
   uint32_t addr, size;
   uint8_t *dirBuf = fat_dir_acquire(clusterNo, &addr, &size);
   if(!dirBuf) {
      debug_printf("fat_read_dir: failed reading cluster %u\n", clusterNo);
      return NULL;
   }
   if(dirBuf == root_dir) {
      dirBuf = kmalloc(size);
      if(!dirBuf)
         return NULL;
      memcpy_fast(dirBuf, root_dir, size);
   }
   *bytes = size;
   return (fat_dir_t*)dirBuf;
}

// stand-in entry for the root dir, which has no entry of its own (cluster 0)
static void fat_set_dummy_root(fat_dir_t *dir) {
   memset(dir, 0, sizeof(fat_dir_t));
   dir->attributes = 0x10;
}

static bool fat_find_in_root(char *filename, fat_dir_t *out_dir) {
   if(strequ(filename, "..")) {
      fat_set_dummy_root(out_dir);
      return true;
   }
   
   // get each file/dir in root
   for(int i = 0; i < fat_bpb->noRootEntries; i++) {
      fat_dir_t *fat_dir = (fat_dir_t*)(root_dir + i * sizeof(fat_dir_t));
      if(fat_dir->filename[0] == 0) break; // no more files/dirs in directory
      if(fat_dir->filename[0] == 0xE5) continue; // deleted entry

      if(fat_entry_matches_filename(fat_dir, filename)) {
         *out_dir = *fat_dir;
         return true;
      }
   }

   return false;
}

// and return info
bool fat_find_in_dir(uint16_t clusterNo, char *filename, fat_dir_t *out_dir) {
   if(clusterNo == 0)
      return fat_find_in_root(filename, out_dir);

   // read a whole cluster (directory) at once
   uint32_t dirAddr, dirSize;
   uint8_t *dirBuf = fat_dir_acquire(clusterNo, &dirAddr, &dirSize);
   if(!dirBuf) {
      debug_printf("fat_find_in_dir: failed reading cluster %u\n", clusterNo);
      return false;
   }

   if(strequ(filename, "..")) {
      *out_dir = *(fat_dir_t*)(dirBuf + sizeof(fat_dir_t)); // entry 1
      kfree(dirBuf);
      return true;
   }
   int entries = dirSize / sizeof(fat_dir_t);
   for(int i = 0; i < entries; i++) {
      fat_dir_t *fat_dir = (fat_dir_t*)(dirBuf + i * sizeof(fat_dir_t));
      if(fat_dir->filename[0] == 0)
         break; // no more files/dirs in directory
      if(fat_dir->filename[0] == 0xE5)
         continue; // deleted entry

      if(fat_entry_matches_filename(fat_dir, filename)) {
         *out_dir = *fat_dir;
         kfree(dirBuf);
         return true;
      }
   }

   kfree(dirBuf);
   return false;
}

bool fat_update_in_dir(uint16_t clusterNo, char *filename, fat_dir_t *dir) {
   uint32_t bufSize;
   uint32_t dirAddr;
   uint8_t *dirBuf = fat_dir_acquire(clusterNo, &dirAddr, &bufSize);
   if(!dirBuf) {
      debug_printf("fat_update_in_dir: failed reading directory for '%s'\n", filename);
      return false;
   }

   int entries = bufSize / sizeof(fat_dir_t);
   for(int i = 0; i < entries; i++) {
      fat_dir_t *fat_dir = (fat_dir_t*)(dirBuf + i * sizeof(fat_dir_t));
      if(fat_dir->filename[0] == 0)
         break; // no more files/dirs in directory
      if(fat_dir->filename[0] == 0xE5)
         continue; // deleted entry

      if(fat_entry_matches_filename(fat_dir, filename)) {
         bool ok = fat_dir_write_entry(dirBuf, dirAddr, i, dir);
         if(!ok)
            debug_printf("Error writing directory entry for '%s'\n", filename);
         fat_dir_release(dirBuf);
         return ok;
      }
   }

   debug_printf("Error: file not found for path '%s'\n", filename);
   fat_dir_release(dirBuf);
   return false;
}

int fat_shrink_cluster_chain(uint16_t startCluster, uint32_t oldSize, uint32_t newSize) {
   if(!fat_valid_cluster(startCluster)) {
      debug_printf("FAT error: bad chain head %u\n", startCluster);
      return -1;
   }
   uint32_t bytesPerCluster = fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector;
   uint32_t oldClusters = (oldSize + bytesPerCluster - 1) / bytesPerCluster;
   uint32_t newClusters = (newSize + bytesPerCluster - 1) / bytesPerCluster;

   if(newClusters >= oldClusters)
      return 0;

   // find last cluster in new chain
   uint16_t cur = startCluster;
   for(uint32_t i = 1; i < newClusters; i++) {
      uint16_t next = ((uint16_t*)fat_table)[cur];
      if(!fat_valid_cluster(next)) break;
      cur = next;
   }

   uint16_t toFree = ((uint16_t*)fat_table)[cur];
   bool ok = fat_table_update_cluster(cur, 0xFFFF); // mark cur as end of chain

   // free remaining clusters in chain
   int freed = 0;
   uint32_t min = cur;
   uint32_t max = cur;
   while(fat_valid_cluster(toFree)) {
      uint16_t next = ((uint16_t*)fat_table)[toFree];
      if(!fat_table_update_cluster(toFree, 0)) // mark as free
         ok = false;
      if(toFree < min) min = toFree;
      if(toFree > max) max = toFree;
      toFree = next;
      freed++;
   }

   if(!fat_table_flush_cache(min, max))
      ok = false;

   if(!ok) {
      debug_printf("FAT error: failed writing shrunk chain from cluster %u\n", startCluster);
      return -1;
   }

   return freed;
}

int fat_extend_cluster_chain(uint16_t startCluster, uint32_t oldSize, uint32_t newSize) {
   uint32_t bytesPerCluster = fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector;
   uint32_t oldClusters = (oldSize + bytesPerCluster - 1) / bytesPerCluster;
   uint32_t newClusters = (newSize + bytesPerCluster - 1) / bytesPerCluster;

   if(oldClusters == 0) oldClusters = 1; // every file owns >=1 cluster from creation

   if(newSize <= oldSize)
      return 0;
   if(!fat_valid_cluster(startCluster)) {
      debug_printf("FAT error: bad chain head %u\n", startCluster);
      return -1;
   }

   // find last cluster in chain
   uint16_t lastCluster = startCluster;
   for(uint32_t i = 1; i < oldClusters; i++) {
      uint16_t next = ((uint16_t*)fat_table)[lastCluster];
      if(!fat_valid_cluster(next)) break;
      lastCluster = next;
   }

   // zero data from old eof to end of eof's cluster
   if(oldSize % bytesPerCluster != 0 || oldSize == 0) {
      uint32_t from = oldSize % bytesPerCluster;
      uint32_t to = newSize - (oldSize - from);
      if(to > bytesPerCluster)
         to = bytesPerCluster;

      uint32_t gapSector = ((lastCluster - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
      uint32_t gapAddr = baseAddr + gapSector * fat_bpb->bytesPerSector;
      uint8_t *gapBuf;
      if(from == 0) {
         // fast path - entire cluster is overwritten, skip read
         gapBuf = kmalloc(bytesPerCluster);
         if(gapBuf)
            memset(gapBuf, 0, bytesPerCluster);
      } else {
         // the bytes before the old eof are unchanged
         gapBuf = hd_reada(gapAddr, bytesPerCluster, 0);
         if(gapBuf)
            memset(gapBuf + from, 0, to - from);
      }
      if(gapBuf == NULL) {
         debug_printf("Error preparing cluster %u to zero\n", lastCluster);
         return -1;
      }
      bool ok = hd_write(gapAddr, bytesPerCluster, gapBuf, 0);
      kfree(gapBuf);
      if(!ok) {
         debug_printf("Error zeroing cluster %u\n", lastCluster);
         return -1;
      }
   }

   if(newClusters <= oldClusters)
      return 0;

   // check fat has enough space, return early if not
   uint32_t needed = newClusters - oldClusters;
   if(needed > fat_free_clusters()) {
      debug_printf("FAT: not enough free clusters (need %u)\n", needed);
      return -1;
   }

   // allocate new clusters
   uint16_t origTail = ((uint16_t*)fat_table)[lastCluster];
   uint16_t prev = lastCluster;
   int allocated = 0;
   uint8_t *zeros = kmalloc(bytesPerCluster);
   if(!zeros) {
      return -1;
   }
   memset(zeros, 0, bytesPerCluster);

   uint16_t searchFrom = 2; // clusters below this are known to be taken
   int min = lastCluster;
   int max = lastCluster;
   for(uint32_t i = oldClusters; i < newClusters; i++) {
      uint16_t freeCluster = searchFrom;
      while(freeCluster < noClusters && ((uint16_t*)fat_table)[freeCluster] != 0)
         freeCluster++;
      if(freeCluster >= noClusters) {
         debug_printf("FAT: out of free clusters\n");
         kfree(zeros);
         fat_unwind_chain(lastCluster, origTail);
         return -1; // no free clusters
      }
      searchFrom = freeCluster + 1;

      if(freeCluster < min) min = freeCluster;
      if(freeCluster > max) max = freeCluster;
      
      // zero new cluster data
      uint32_t clusterFirstSector = ((freeCluster - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
      uint32_t clusterAddr = baseAddr + clusterFirstSector * fat_bpb->bytesPerSector;
      if(!hd_write(clusterAddr, bytesPerCluster, zeros, 0)) {
         debug_printf("Error zeroing new cluster %u\n", freeCluster);
         kfree(zeros);
         fat_unwind_chain(lastCluster, origTail);
         return -1;
      }

      // mark new cluster as end of chain (0xFFFF) and point prev at it
      if(!fat_table_update_cluster(freeCluster, 0xFFFF) || !fat_table_update_cluster(prev, freeCluster)) {
         debug_printf("Error writing fat table for cluster %u\n", freeCluster);
         kfree(zeros);
         fat_unwind_chain(lastCluster, origTail);
         return -1;
      }
      prev = freeCluster;
      allocated++;
   }
   if(!fat_table_flush_cache(min, max)) {
      debug_printf("FAT error: failed flushing table for chain from cluster %u\n", startCluster);
      kfree(zeros);
      fat_unwind_chain(lastCluster, origTail);
      fat_table_flush_cache(min, max); // part of the chain may have reached disk, best effort
      return -1;
   }
   kfree(zeros);

   return allocated;
}

bool fat_new_file(int parentCluster, char *filename, fat_dir_t *out_dir) {
   // find parent dir
   uint32_t bufSize, dirAddr;
   uint8_t *dirBuf = fat_dir_acquire(parentCluster, &dirAddr, &bufSize);
   if(!dirBuf) {
      debug_printf("fat_new_file: failed reading directory cluster '%u'\n", parentCluster);
      return false;
   }

   fat_dir_t filedir;
   memset(&filedir, 0, sizeof(fat_dir_t));
   if(!fat_format_filename(filename, (char*)filedir.filename)) {
      debug_printf("Invalid filename '%s'\n", filename);
      fat_dir_release(dirBuf);
      return false;
   }
   filedir.attributes = 0x20; // file
   filedir.firstClusterNo = 0; // to be set later
   filedir.fileSize = 0;

   // find free cluster
   uint16_t freeCluster = 2;
   while(freeCluster < noClusters && ((uint16_t*)fat_table)[freeCluster] != 0)
      freeCluster++;
   if(freeCluster >= noClusters) {
      debug_printf("Error: no free clusters\n");
      fat_dir_release(dirBuf);
      return false;
   }
   filedir.firstClusterNo = freeCluster;

   // find free entry in directory
   int entries = bufSize / sizeof(fat_dir_t);
   int freeEntry = -1;
   for(int i = 0; i < entries; i++) {
      fat_dir_t *fat_dir = (fat_dir_t*)(dirBuf + i * sizeof(fat_dir_t));
      if(memcmp((char*)fat_dir->filename, (char*)filedir.filename, 11) == 0) {
         debug_printf("Error: file already exists\n");
         fat_dir_release(dirBuf);
         return false;
      }
      if(fat_dir->filename[0] == '\0') {
         freeEntry = i; // found a free entry
         break;
      }
   }

   bool found = freeEntry >= 0;
   if(found) {
      if(!fat_dir_write_entry(dirBuf, dirAddr, freeEntry, &filedir)) {
         debug_printf("fat_new_file: Error writing directory entry for '%s' in dir cluster %u\n", filename, parentCluster);
         found = false;
      } else {
         // claim the cluster and get it onto disk before reporting success
         if(!fat_table_update_cluster(freeCluster, 0xFFFF) // mark as end of chain
         || !fat_table_flush_cache(freeCluster, freeCluster))
            found = false;
      }
   } else {
      debug_printf("fat_new_file: No free entries found in dir cluster %u\n", parentCluster);
   }

   if(!found && ((uint16_t*)fat_table)[freeCluster] != 0) {
      // release the reserved cluster, it may already have reached disk
      fat_table_update_cluster(freeCluster, 0);
      fat_table_flush_cache(freeCluster, freeCluster); // best effort
   }

   fat_dir_release(dirBuf);

   *out_dir = filedir;

   return found;
}

int fat_resize_file(int parentCluster, char *filename, uint32_t size) {
   fat_dir_t dir;
   if(!fat_find_in_dir(parentCluster, filename, &dir))
      return -1;

   uint32_t clusterNo = dir.firstClusterNo;
   uint32_t oldsize = dir.fileSize;

   if(size < oldsize) {
      int freed = fat_shrink_cluster_chain(clusterNo, oldsize, size);
      if(freed < 0) {
         debug_printf("Error shrinking cluster chain\n");
         return -2;
      }
      debug_printf("Freed %u clusters\n", freed);
   } else if(size > oldsize) {
      int allocated = fat_extend_cluster_chain(clusterNo, oldsize, size);
      if(allocated < 0) {
         debug_printf("Error extending cluster chain\n");
         return -2;
      }
   } else {
      return 0;
   }

   dir.fileSize = size;

   // update the file size in the directory entry
   if(!fat_update_in_dir(parentCluster, filename, &dir)) {
      debug_printf("Error updating directory entry\n");
      return -3;
   }

   return 0;
}

int fat_write_file_at(int parentCluster, char *filename, uint8_t *buffer, uint32_t offset, uint32_t size, int task) {
   fat_dir_t dir;
   if(!fat_find_in_dir(parentCluster, filename, &dir))
      return -1;

   uint32_t clusterNo = dir.firstClusterNo;
   uint32_t clusterSize = fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector;
   uint32_t oldsize = dir.fileSize;

   if(clusterNo != 0 && !fat_valid_cluster(clusterNo)) {
      debug_printf("Error: '%s' has bad first cluster %u\n", filename, clusterNo);
      return -2;
   }

   uint8_t *clusterBuf = kmalloc(clusterSize);
   if(!clusterBuf) {
      debug_printf("fat_write_file_at: couldn't allocate cluster buffer\n");
      return -3;
   }

   uint32_t newsize = offset + size;
   if(newsize > oldsize) {
      int allocated = fat_extend_cluster_chain(clusterNo, oldsize, newsize);
      if(allocated < 0) {
         debug_printf("Error extending cluster chain\n");
         kfree(clusterBuf);
         return -4;
      }
   }

   // skip to first cluster from offset
   uint32_t offset_remaining = offset;
   uint16_t curCluster = clusterNo;
   while(offset_remaining >= clusterSize) {
      uint16_t next = ((uint16_t*)fat_table)[curCluster];
      if(!fat_valid_cluster(next)) {
         debug_printf("fat_write_file_at: hit eof/bad cluster before offset");
         kfree(clusterBuf);
         return -5;
      }
      curCluster = next;
      offset_remaining -= clusterSize;
   }

   uint32_t write_offset = offset % clusterSize; // offset into first cluster

   // update each cluster
   uint32_t bytesRemaining = size;
   uint32_t bytesWritten = 0;
   while(bytesRemaining > 0) {
      // calculate the first sector of this cluster
      uint32_t diskSector = ((curCluster - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
      uint32_t sectorAddr = baseAddr + diskSector * fat_bpb->bytesPerSector;

      uint32_t consumed = clusterSize - write_offset;
      if(consumed > bytesRemaining)
         consumed = bytesRemaining;
      if(write_offset > 0 || bytesRemaining < clusterSize) {
         // partial cluster
         if(!hd_read(sectorAddr, clusterSize, clusterBuf, 0)) {
            debug_printf("Error reading cluster %u\n", curCluster);
            kfree(clusterBuf);
            return -6;
         }
      }
      int copied = copy_from_task(task, clusterBuf + write_offset, buffer + bytesWritten, consumed);
      if(copied != (int)consumed) {
         debug_printf("fat_write_file_at: task %i's buffer no longer mapped\n", task);
         break; // partial write
      }
      write_offset = 0;
      if(!hd_write(sectorAddr, clusterSize, clusterBuf, 0)) {
         debug_printf("Error writing cluster %u\n", curCluster);
         break; // report what did make it to disk
      }

      bytesRemaining -= consumed;
      bytesWritten += consumed;
      // get next cluster in chain
      uint16_t next = ((uint16_t*)fat_table)[curCluster];
      if(!fat_valid_cluster(next)) {
         // end of chain/bad
         break;
      }
      curCluster = next;
      kernel_yield_if_blocking();
   }

   kfree(clusterBuf);

   if(offset + bytesWritten > oldsize) {
      // update the file size in the directory entry
      dir.fileSize = offset + bytesWritten;
      if(!fat_update_in_dir(parentCluster, filename, &dir)) {
         debug_printf("Error updating directory entry\n");
         return -7;
      }
   }

   return bytesWritten;
}

bool fat_new_dir(int parentCluster, char *filename) {
   // create dir
   fat_dir_t dir;
   memset(&dir, 0, sizeof(fat_dir_t));

   if(!fat_format_filename(filename, (char*)dir.filename)) {
      debug_printf("fat_new_dir: invalid name '%s'\n", filename);
      return false;
   }
   dir.attributes = 0x10; // directory
   dir.firstClusterNo = 0; // to be set later
   dir.fileSize = 0;

   // find free cluster
   uint16_t freeCluster = 2;
   while(freeCluster < noClusters && ((uint16_t*)fat_table)[freeCluster] != 0)
      freeCluster++;
   if(freeCluster >= noClusters) {
      debug_printf("Error: no free clusters\n");
      return false;
   }
   if(!fat_table_update_cluster(freeCluster, 0xFFFF)) { // claim cluster, mark as end of chain
      debug_printf("Error writing fat table for cluster %u\n", freeCluster);
      return false;
   }
   dir.firstClusterNo = freeCluster;
   // clear cluster
   uint32_t newDirSector = ((freeCluster - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
   uint32_t newDirAddr = baseAddr + newDirSector * fat_bpb->bytesPerSector;
   uint32_t clusterSize = fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector;
    
   // .
   fat_dir_t dot_entry;
   memset(&dot_entry, 0, sizeof(fat_dir_t));
   memset(dot_entry.filename, ' ', 11);
   dot_entry.filename[0] = '.';
   dot_entry.attributes = 0x10;
   dot_entry.firstClusterNo = freeCluster;
   dot_entry.fileSize = 0;
    
   // ..
   fat_dir_t dotdot_entry;
   memset(&dotdot_entry, 0, sizeof(fat_dir_t));
   memset(dotdot_entry.filename, ' ', 11);
   dotdot_entry.filename[0] = '.';
   dotdot_entry.filename[1] = '.';
   dotdot_entry.attributes = 0x10;
   dotdot_entry.firstClusterNo = parentCluster;
   dotdot_entry.fileSize = 0;

    // zero new cluster
   uint8_t *clusterBuf = kmalloc(clusterSize);
   if(!clusterBuf) {
      debug_printf("fat_new_dir: kmalloc failed\n");
      fat_table_update_cluster(freeCluster, 0); // return cluster
      return false;
   }
   memset(clusterBuf, 0, clusterSize);
   // add dot entries
   memcpy(clusterBuf, &dot_entry, sizeof(fat_dir_t));
   memcpy(clusterBuf + sizeof(fat_dir_t), &dotdot_entry, sizeof(fat_dir_t));

   bool ok = hd_write(newDirAddr, clusterSize, clusterBuf, 0);
   kfree(clusterBuf);
   if(!ok) {
      // zero write failed
      debug_printf("Error writing new directory cluster %u\n", freeCluster);
      fat_table_update_cluster(freeCluster, 0); // return cluster
      return false;
   }

   uint32_t bufSize;
   uint32_t dirAddr;
   uint8_t *dirBuf = fat_dir_acquire(parentCluster, &dirAddr, &bufSize);

   bool success = false;

   if(dirBuf) {
      // look for free entry in dir
      int entries = bufSize / sizeof(fat_dir_t);
      int freeEntry = -1;
      for(int i = 0; i < entries; i++) {
         fat_dir_t *fat_dir = (fat_dir_t*)(dirBuf + i * sizeof(fat_dir_t));
         if(memcmp((char*)fat_dir->filename, (char*)dir.filename, 11) == 0) {
            debug_printf("Error: dir already exists\n");
            break;
         }

         if(fat_dir->filename[0] == '\0') {
            freeEntry = i; // found a free entry
            break;
         }
      }

      if(freeEntry >= 0) {
         if(fat_dir_write_entry(dirBuf, dirAddr, freeEntry, &dir)
         && fat_table_flush_cache(freeCluster, freeCluster)) {
            success = true;
         }
      }
   }

   if(!success) {
      // return cluster - the claim may already have reached disk
      fat_table_update_cluster(freeCluster, 0);
      fat_table_flush_cache(freeCluster, freeCluster); // best effort
   }

   fat_dir_release(dirBuf);
   return success;
}

// read file into user buffer
int fat_read_file_user(uint16_t clusterNo, uint8_t *buffer, uint32_t offset, uint32_t size, int task) {
   if(!fat_valid_cluster(clusterNo)) {
      debug_printf("fat_read_file: bad chain head %u\n", clusterNo);
      return -1;
   }
   if(size == 0) return 0;

   uint32_t clusterSize = fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector;

   task_state_t *task_state = &gettasks()[task];

   uint32_t readBytes = 0;

   // skip clusters up to offset
   uint16_t curCluster = clusterNo;
   while(offset >= clusterSize) {
      uint16_t tableVal = ((uint16_t*)fat_table)[curCluster];
      if(!fat_valid_cluster(tableVal)) {
         debug_printf("fat_read: bad cluster or eof %u val %u\n", curCluster, tableVal);
         return -1; // hit bad cluster or end of chain before offset
      } else {
         offset -= clusterSize;
         curCluster = tableVal; // table value is the next cluster
      }
   }

   // read a cluster at a time
   uint8_t *clusterBuf = (uint8_t*)kmalloc(clusterSize);
   if(!clusterBuf)
      return -1;

   while(true) {
      uint32_t curClusterSector = ((curCluster - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
      uint32_t diskAddr = baseAddr + curClusterSector * fat_bpb->bytesPerSector + offset;
      uint32_t clusterReadSize = clusterSize - offset;
      if(readBytes + clusterReadSize > size)
         clusterReadSize = size - readBytes;
      
      if(!hd_read(diskAddr, clusterReadSize, clusterBuf, 0)) {
         debug_printf("fat_read: error reading cluster %u\n", curCluster);
         break; // partial read
      }
      int written = copy_to_task(task, buffer + readBytes, clusterBuf, clusterReadSize);
      if(written < 0) {
        debug_printf("fat_read: error writing to task %i memory 0x%h size %u\n", task_state->task_id, buffer, clusterReadSize);
        break;
      }
      readBytes += written;
      offset = 0;

      if(readBytes >= size || (uint32_t)written < clusterReadSize)
         break; // finished read or hit end of buffer map

      // check if theres more clusters to read
      uint16_t tableVal = ((uint16_t*)fat_table)[curCluster];
      if(!fat_valid_cluster(tableVal)) {
         // end of chain or bad/freed cluster
         debug_printf("fat_read: bad cluster or eof %u val %u\n", curCluster, tableVal);
         break;
      } else {
         curCluster = tableVal; // table value is the next cluster
      }
      kernel_yield_if_blocking();
   }

   kfree(clusterBuf);
   return readBytes > 0 ? (int)readBytes : -1;
}

// reads file contents into new buffer, used by kernel
// usermode uses version above
uint8_t *fat_read_file(uint16_t clusterNo, uint32_t size) {
   if(!fat_valid_cluster(clusterNo)) {
      debug_printf("fat_read_file: bad chain head %u\n", clusterNo);
      return NULL;
   }

   bool readEntireFile = (size == 0); // read entry entry as stored on disk or the size supplied

   // read entire fat table

   // get no clusters
   uint16_t c = clusterNo;
   uint16_t clusterCount = 1;
   while(clusterCount <= noClusters) {
      uint16_t tableVal = ((uint16_t*)fat_table)[c];
      if(!fat_valid_cluster(tableVal)) {
         break;
      } else {
         c = tableVal;
         clusterCount++;
      }
   }

   if(clusterCount >= noClusters) {
      debug_printf("fat_read_file: cycle detected in chain starting %u\n", clusterNo);
      return NULL;
   }

   uint32_t fileSizeDisk = clusterCount*fat_bpb->sectorsPerCluster*fat_bpb->bytesPerSector; // size on disk

   uint32_t allocate = (readEntireFile) ? fileSizeDisk : size;
   uint8_t *fileContents = kmalloc(allocate);
   if(!fileContents) {
      return NULL;
   }

   uint32_t byte = 0;
   c = clusterNo;
   while(true) { // until we reach the end of the cluster chain or byte >= size
      // read all sectors of cluster
      uint32_t currentClusterSector = ((c - 2) * fat_bpb->sectorsPerCluster) + firstDataSector;
      uint32_t diskAddr = baseAddr + currentClusterSector * fat_bpb->bytesPerSector;
      uint8_t *clusterBuf = hd_reada(diskAddr, fat_bpb->sectorsPerCluster * fat_bpb->bytesPerSector, 0);
      if(!clusterBuf) {
         debug_printf("fat_read_file: failed reading cluster %u\n", c);
         kfree(fileContents);
         return NULL;
      }
      bool done = false;
      for(int i = 0; i < fat_bpb->sectorsPerCluster && !done; i++) {
         uint8_t *buf = clusterBuf + i * fat_bpb->bytesPerSector;
         for(int b = 0; b < fat_bpb->bytesPerSector; b++) {
            if(byte >= (uint32_t)allocate) {
               done = true;
               break;
            }
            fileContents[byte++] = buf[b];
         }
      }
      kfree(clusterBuf);
      if(done) break;
      kernel_yield_if_blocking();

      // check if theres more clusters to read
      uint16_t tableVal = ((uint16_t*)fat_table)[c];
      if(!fat_valid_cluster(tableVal)) {
         break;
      } else { 
         c = tableVal; // table value is the next cluster
      }
   }

   return fileContents;

}

bool fat_rename(int parentCluster, char *filename, char *newname) {
   // get parent
   uint32_t dirAddr, dirSize;
   uint8_t *dirBuf = fat_dir_acquire(parentCluster, &dirAddr, &dirSize);
   if(!dirBuf) {
      debug_printf("fat_rename: failed reading directory\n");
      return false;
   }

   char fat_newname[11];
   if(!fat_format_filename(newname, fat_newname)) {
      debug_printf("fat_rename: invalid name\n");
      fat_dir_release(dirBuf);
      return false;
   }

   int entries = dirSize / sizeof(fat_dir_t);
   int found_i = -1;
   for(int i = 0; i < entries; i++) {
      fat_dir_t *fat_dir = (fat_dir_t*)(dirBuf + i * sizeof(fat_dir_t));
      if(fat_entry_matches_filename(fat_dir, newname) && !strequ(filename, newname)) {
         // file with name already exists
         fat_dir_release(dirBuf);
         return false;
      }
      if(fat_entry_matches_filename(fat_dir, filename))
         found_i = i;
   }
   if(found_i < 0) {
      debug_printf("fat_rename: File not found\n");
      fat_dir_release(dirBuf);
      return false;
   }
   fat_dir_t *file = (fat_dir_t*)(dirBuf + found_i * sizeof(fat_dir_t));
   memcpy(file->filename, fat_newname, 11);
   bool success = fat_dir_write_entry(dirBuf, dirAddr, found_i, file);
   fat_dir_release(dirBuf);
   if(!success)
      debug_printf("fat_rename: Error writing directory\n");

   return success;
}

bool fat_follow_path_chain(int firstClusterNo, char *pathElement, fat_dir_t *dir, fat_dir_t *out_dir) {
   int len = strlen(pathElement);
   if(len == 0) {
      if(!dir)
         fat_set_dummy_root(out_dir);
      else
         *out_dir = *dir;
      return true;
   }

   if(len > 12)
      return false;

   if(strequ(pathElement, ".")) {
      if(dir)
         *out_dir = *dir;
      else
         fat_set_dummy_root(out_dir);
      return true;
   }

   return fat_find_in_dir(firstClusterNo, pathElement, out_dir);
}

bool fat_parse_path_rel(int startCluster, char *path, bool isFile, int *out_parentCluster, fat_dir_t *out_dir) {
   if(strlen(path) >= MAX_PATH) return false;
   char pathRemaining[MAX_PATH], tmp[MAX_PATH], pathElement[MAX_PATH];
   strcpy(pathRemaining, path);

   fat_dir_t readDir;
   fat_set_dummy_root(&readDir);
   readDir.firstClusterNo = startCluster;
   fat_dir_t *curDir = startCluster == 0 ? NULL : &readDir; // NULL = root
   int clusterNo = startCluster;

   if(out_parentCluster)
      *out_parentCluster = -1;

   while(strsplit(pathElement, tmp, pathRemaining, '/')) {
      strcpy(pathRemaining, tmp);

      if(strlen(pathElement) == 0)
         continue;

      if(!fat_follow_path_chain(clusterNo, pathElement, curDir, &readDir))
         return false; // not found

      if(!(readDir.attributes & 0x10))
         return false; // intermediate element isn't a dir

      clusterNo = readDir.firstClusterNo;

      if(readDir.firstClusterNo == 0) // dummy root dir
         curDir = NULL;
      else
         curDir = &readDir;
   }

   if(out_parentCluster)
      *out_parentCluster = clusterNo;

   if(!isFile) {
      // don't follow into the file itself
      if(curDir)
         *out_dir = *curDir;
      else
         fat_set_dummy_root(out_dir); // parent is root
      return true;
   }
   
   if(!fat_follow_path_chain(clusterNo, pathRemaining, curDir, &readDir))
      return false;

   *out_dir = readDir;
   return true;
}

// relative to root
bool fat_parse_path(char *path, bool isFile, fat_dir_t *out_dir) {
   return fat_parse_path_rel(0, path, isFile, NULL, out_dir);
}

static bool fat_free_cluster_chain(uint32_t firstCluster) {
   bool ok = true;
   uint16_t head = firstCluster;
   uint16_t cur = head;
   uint32_t min = cur;
   uint32_t max = cur;
   while(fat_valid_cluster(cur)) {
      uint16_t next = ((uint16_t*)fat_table)[cur];
      if(!fat_table_update_cluster(cur, 0))
         ok = false;
      if(cur < min) min = cur;
      if(cur > max) max = cur;
      cur = next;
   }
   if(!fat_table_flush_cache(min, max))
      ok = false;
   if(ok) return true;
   debug_printf("FAT error: failed freeing chain from cluster %u\n", head);
   return false;
}

static bool fat_dir_is_empty(uint32_t firstCluster) {
   // check directory is empty (only . and .. entries allowed)
   uint32_t dirSize;
   fat_dir_t *dirBuf = fat_read_dir(firstCluster, &dirSize);
   if(!dirBuf) return false;
   int entries = dirSize/sizeof(fat_dir_t);
   bool empty = true;
   for(int i = 0; i < entries; i++) {
      fat_dir_t *e = &dirBuf[i];
      if(e->filename[0] == 0) break;
      if(e->filename[0] == 0xE5) continue; // deleted
      if(e->filename[0] == '.' && (e->filename[1] == ' ' || e->filename[1] == '.')) continue; // . or ..
      empty = false;
      break;
   }
   kfree(dirBuf);
   return empty;
}

bool fat_delete_entry(int parentCluster, fat_dir_t entry, char *filename, bool is_dir) {
   if(((entry.attributes & 0x10)!=0) != is_dir) {
      debug_printf("fat_delete_entry: invalid file type\n");
      return false;
   }
   if(is_dir && !fat_dir_is_empty(entry.firstClusterNo)) {
      debug_printf("fat_delete_entry: dir is not empty\n");
      return false;
   }

   entry.filename[0] = 0xE5; // mark as deleted in parent dir
   bool ok = fat_update_in_dir(parentCluster, filename, &entry);
   if(ok) ok = fat_free_cluster_chain(entry.firstClusterNo);
   return ok;
}

bool fat_find_dir_name(int parentCluster, int cluster, char name[FS_MAX_FILENAME]) {
   uint32_t bytes;
   fat_dir_t *items = fat_read_dir(parentCluster, &bytes);
   if(!items) return false;

   bool found = false;
   for(uint32_t i = 0; i < bytes/sizeof(fat_dir_t); i++) {
      fat_dir_t *item = &items[i];
      if(item->filename[0] == 0) break; // no more files/dirs in directory
      if(item->filename[0] == 0xE5) continue; // deleted entry
      if((item->attributes & 0x10) && item->firstClusterNo == cluster) {
         fat_to_fs_filename(item, name);
         found = true;
         break;
      }
   }
   kfree(items);
   return found;
}

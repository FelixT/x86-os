#ifndef FAT_H
#define FAT_H

#include <stdint.h>
#include <stdbool.h>

#include "memory.h"
#include "gui.h"
#include "lib/string.h"
#include "lib/api.h"

// https://www.freebsd.org/cgi/man.cgi?query=newfs_msdos&apropos=0&sektion=0&manpath=FreeBSD+5.2-RELEASE&format=html
// BPB / bios parameter block
typedef struct {
   uint8_t start[3];
   uint8_t identifier[8];
   uint16_t bytesPerSector;
   uint8_t sectorsPerCluster;
   uint16_t noReservedSectors;
   uint8_t noTables;
   uint16_t noRootEntries;
   uint16_t noSectors;
   uint8_t mediaDescriptor;
   uint16_t sectorsPerFat;
   uint16_t sectorsPerTrack;
   uint16_t noDriveHeads;
   uint32_t noHiddenSectors;
   uint32_t largeNoSectors; // used if value doesn't fit noSectors
} __attribute__((packed)) fat_bpb_t;

// extended boot record
typedef struct {
   uint8_t driveNo;
   uint8_t flags;
   uint8_t signature;
   uint32_t volumeID;
   uint8_t volumeLabel[11];
   uint8_t fatTypeStr[8];
   uint32_t bootCode[112];
   uint16_t bootSignature;
} __attribute__((packed)) fat_ebr_t;

typedef struct {
   uint8_t filename[11];
   uint8_t attributes;
   uint8_t reserved;
   uint8_t creationTimeFine; // in 10ths of a second
   uint16_t creationTime;
   uint16_t creationDate;
   uint16_t lastAccessDate;
   uint16_t zero; // high 16 bits of entry's first cluster no in other fat vers
   uint16_t lastModifyTime;
   uint16_t lastModifyDate;
   uint16_t firstClusterNo;
   uint32_t fileSize; // bytes
} __attribute__((packed)) fat_dir_t;

bool fat_setup();
uint32_t fat_max_file_size();

void fat_to_fs_filename(fat_dir_t *item, char out[FS_MAX_FILENAME]);
fat_dir_t *fat_read_dir(uint16_t clusterNo, uint32_t *bytes);
bool fat_parse_path(char *path, bool isFile, fat_dir_t *dir);
bool fat_parse_path_rel(int startCluster, char *path, bool isFile, int *out_parentCluster, fat_dir_t *out_dir);
uint8_t *fat_read_file(uint16_t clusterNo, uint32_t size);
int fat_write_file_at(int parentCluster, char *filename, uint8_t *buffer, uint32_t offset, uint32_t size, int task);
int fat_resize_file(int parentCluster, char *filename, uint32_t size);
bool fat_new_dir(int parentCluster, char *filename);
bool fat_new_file(int parentCluster, char *filename, fat_dir_t *out_dir);
int fat_read_file_user(uint16_t clusterNo, uint8_t *buffer, uint32_t offset, uint32_t size, int task);
bool fat_entry_matches_filename(fat_dir_t *fat_dir, char *filename);
bool fat_rename(int parentCluster, char *filename, char *newname);
bool fat_delete_entry(int parentCluster, fat_dir_t entry, char *filename, bool is_dir);
bool fat_find_dir_name(int parentCluster, int cluster, char name[FS_MAX_FILENAME]);
bool fat_find_in_dir(uint16_t clusterNo, char *filename, fat_dir_t *out_dir);

#endif
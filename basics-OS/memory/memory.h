#ifndef BASICS_OS_MEMORY_H
#define BASICS_OS_MEMORY_H

#include <stdbool.h>
#include <stdint.h>

#define DISK_BLOCK_WORDS 128
#define DISK_BLOCK_COUNT 16
#define DISK_WORD_COUNT (DISK_BLOCK_WORDS * DISK_BLOCK_COUNT)

#define FS_DIRECTORY_BLOCK 1
#define FS_DATA_START_BLOCK 2
#define FS_MAX_FILES ((DISK_BLOCK_WORDS - 1) / 4)

/* Loads the 128-word boot sector into memory[0..127]. Returns true on success. */
bool load_boot_sector(uint16_t memory[DISK_BLOCK_WORDS], const char *disk_filename);

#endif

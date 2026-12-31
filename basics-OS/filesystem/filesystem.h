#ifndef BASICS_OS_FILESYSTEM_H
#define BASICS_OS_FILESYSTEM_H

#include "../cpu/cpu.h"
#include "../memory/memory.h"
#include <stdbool.h>
#include <stdint.h>

void unpack_filename(char *dest, uint16_t w1, uint16_t w2);
bool fs_read_file(const char *disk_filename, const char *filename,
                  uint16_t *dest_buffer, uint16_t *out_size);
void fs_list_files(const char *disk_filename);

#endif

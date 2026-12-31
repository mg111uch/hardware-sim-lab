#include "memory.h"

#include <stdio.h>

bool load_boot_sector(uint16_t memory[DISK_BLOCK_WORDS], const char *disk_filename) {
    FILE *fdisk = fopen(disk_filename, "rb");
    if (!fdisk) {
        fprintf(stderr, "Error opening disk image: %s\n", disk_filename);
        return false;
    }

    if (fread(memory, sizeof(uint16_t), DISK_BLOCK_WORDS, fdisk) != DISK_BLOCK_WORDS) {
        fprintf(stderr, "Error reading boot sector\n");
        fclose(fdisk);
        return false;
    }

    fclose(fdisk);
    return true;
}

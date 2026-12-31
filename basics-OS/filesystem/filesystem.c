#include "filesystem.h"

#include <stdio.h>
#include <string.h>

void unpack_filename(char *dest, uint16_t w1, uint16_t w2) {
    dest[0] = (w1 >> 8) & 0xFF;
    dest[1] = w1 & 0xFF;
    dest[2] = (w2 >> 8) & 0xFF;
    dest[3] = w2 & 0xFF;
    dest[4] = '\0';
    for (int i = 3; i >= 0; i--) {
        if (dest[i] == ' ' || dest[i] == 0) {
            dest[i] = '\0';
        } else {
            break;
        }
    }
}

bool fs_read_file(
    const char *disk_filename,
    const char *filename,
    uint16_t *dest_buffer,
    uint16_t *out_size
) {
    FILE *fdisk = fopen(disk_filename, "rb");
    if (!fdisk) return false;

    uint16_t disk_image[DISK_WORD_COUNT];

    size_t words_read = fread(
        disk_image,
        sizeof(uint16_t),
        DISK_WORD_COUNT,
        fdisk
    );

    fclose(fdisk);

    if (words_read != DISK_WORD_COUNT) {
        return false;
    }

    uint16_t num_files = disk_image[128];
    if (num_files > FS_MAX_FILES) {
        return false;
    }

    int offset = FS_DIRECTORY_BLOCK * DISK_BLOCK_WORDS + 1;

    for (int i = 0; i < num_files; i++) {
        char fname[5];
        if (offset + 4 >
            (FS_DIRECTORY_BLOCK + 1) * DISK_BLOCK_WORDS) {
            return false;
        }
        uint16_t w1 = disk_image[offset++];
        uint16_t w2 = disk_image[offset++];
        uint16_t start_block = disk_image[offset++];
        uint16_t size = disk_image[offset++];

        unpack_filename(fname, w1, w2);

        if (strcmp(fname, filename) == 0) {
            if (start_block >= DISK_BLOCK_COUNT ||
                size > DISK_BLOCK_WORDS ||
                (size_t)start_block * DISK_BLOCK_WORDS + size > DISK_WORD_COUNT) {
                return false;
            }

            for (int j = 0; j < size; j++) {
                dest_buffer[j] = disk_image[start_block * 128 + j];
            }
            *out_size = size;
            return true;
        }
    }
    return false;
}

void fs_list_files(const char *disk_filename) {
    FILE *fdisk = fopen(disk_filename, "rb");
    if (!fdisk) return;

    uint16_t disk_image[DISK_WORD_COUNT];

    size_t words_read = fread(
        disk_image,
        sizeof(uint16_t),
        DISK_WORD_COUNT,
        fdisk
    );

    fclose(fdisk);

    if (words_read != DISK_WORD_COUNT) {
        printf("\n[FS ERROR]: Invalid disk image.\n");
        return;
    }

    uint16_t num_files = disk_image[128];
    if (num_files > FS_MAX_FILES) {
        printf("\n[FS ERROR]: Corrupted directory.\n");
        return;
    }

    int offset = FS_DIRECTORY_BLOCK * DISK_BLOCK_WORDS + 1;

    printf("\n[FS DIRECTORY - FILES ON DISK]:\n");
    for (int i = 0; i < num_files; i++) {
        char fname[5];
        if (offset + 4 > (FS_DIRECTORY_BLOCK + 1) * DISK_BLOCK_WORDS) {
            printf("\n[FS ERROR]: Directory overflow.\n");
            return;
        }
        uint16_t w1 = disk_image[offset++];
        uint16_t w2 = disk_image[offset++];
        uint16_t start_block = disk_image[offset++];
        uint16_t size = disk_image[offset++];

        if (start_block >= DISK_BLOCK_COUNT ||
            size > DISK_BLOCK_WORDS ||
            (size_t)start_block * DISK_BLOCK_WORDS + size > DISK_WORD_COUNT) {
            printf("  - INVALID FILE ENTRY\n");
            continue;
        }

        unpack_filename(fname, w1, w2);
        printf("  - %s (Block: %d, Size: %d words)\n", fname, start_block, size);
    }
    printf("\n");
}

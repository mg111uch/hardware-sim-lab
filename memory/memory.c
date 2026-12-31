#include "memory.h"
#include "bus.h"
#include "signal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t mem[OHL_RAM16_WORDS];
} Ram16Data;

static void ram16_destroy(void *data) { free(data); }

static uint8_t read_addr8(const Component *c)
{
    uint8_t a = 0;
    for (int i = 0; i < 8; i++)
        if (sig_is_one(c->in[i])) a |= (uint8_t)(1u << i);
    return a;
}

static void ram16_eval(Component *c)
{
    Ram16Data *st = (Ram16Data *)c->data;
    if (sig_is_one(c->in[25]) && st) {
        bus_drive_word(c, 0, st->mem[read_addr8(c)]);
    } else {
        for (int i = 0; i < 16; i++) c->out[i] = SIG_Z;
    }
}

static void ram16_clock(Component *c)
{
    Ram16Data *st = (Ram16Data *)c->data;
    if (!st || !sig_is_one(c->in[24]) || sig_is_one(c->in[25])) return;
    if (!bus_word_known(c, 8)) return;
    st->mem[read_addr8(c)] = bus_get_word(c, 8);
}

Component *ram16_create(const char *name)
{
    Ram16Data *st = calloc(1, sizeof(*st));
    if (!st) abort();
    Component *c = component_create(name, "RAM16", 26, 16,
                                    ram16_eval, ram16_clock, st, ram16_destroy);
    if (!c) abort();
    return c;
}

int ram16_write_word(Component *ram, uint16_t addr, uint16_t value)
{
    if (!ram || strcmp(ram->kind, "RAM16") != 0 || addr >= OHL_RAM16_WORDS)
        return -1;
    ((Ram16Data *)ram->data)->mem[addr] = value;
    return 0;
}

int ram16_read_word(const Component *ram, uint16_t addr, uint16_t *out)
{
    if (!ram || strcmp(ram->kind, "RAM16") != 0 || addr >= OHL_RAM16_WORDS || !out)
        return -1;
    *out = ((Ram16Data *)ram->data)->mem[addr];
    return 0;
}

static int read_disk_words(const char *path, uint16_t *dst, uint16_t count)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t got = fread(dst, sizeof(uint16_t), count, f);
    fclose(f);
    return (got == count) ? 0 : -1;
}

int ram16_load_block(Component *ram, const char *disk_filename,
                     uint16_t block, uint16_t dst_addr, uint16_t count)
{
    if (!ram || strcmp(ram->kind, "RAM16") != 0 || !disk_filename) return -1;
    if (block >= OHL_DISK_BLOCKS || count > OHL_DISK_BLOCK_WORDS ||
        (uint32_t)dst_addr + count > OHL_RAM16_WORDS) return -1;
    uint16_t buf[OHL_DISK_BLOCK_WORDS];
    FILE *f = fopen(disk_filename, "rb");
    if (!f) return -1;
    if (fseek(f, (long)block * OHL_DISK_BLOCK_WORDS * (long)sizeof(uint16_t),
              SEEK_SET) != 0) { fclose(f); return -1; }
    size_t got = fread(buf, sizeof(uint16_t), count, f);
    fclose(f);
    if (got != count) return -1;
    Ram16Data *st = (Ram16Data *)ram->data;
    memcpy(&st->mem[dst_addr], buf, (size_t)count * sizeof(uint16_t));
    return 0;
}

typedef struct {
    uint16_t disk[OHL_DISK_WORDS];
    uint16_t block;
    uint16_t offset;
    int loaded;
} Disk16Data;

static void disk16_destroy(void *data) { free(data); }

static void disk16_eval(Component *c)
{
    Disk16Data *st = (Disk16Data *)c->data;
    if (!st || !sig_is_one(c->in[19])) {
        for (int i = 0; i < 16; i++) c->out[i] = SIG_Z;
        return;
    }
    uint32_t reg = (uint32_t)sig_is_one(c->in[1]) * 2u +
                   (uint32_t)sig_is_one(c->in[0]);
    if (reg == 2u && st->loaded)
        bus_drive_word(c, 0, st->disk[st->block * (uint32_t)OHL_DISK_BLOCK_WORDS + st->offset]);
    else if (reg == 3u)
        bus_drive_word(c, 0, (uint16_t)(st->loaded ? 1u : 0u));
    else
        for (int i = 0; i < 16; i++) c->out[i] = SIG_Z;
}

static void disk16_clock(Component *c)
{
    Disk16Data *st = (Disk16Data *)c->data;
    if (!st || !sig_is_one(c->in[18]) || !bus_word_known(c, 2)) return;
    uint32_t reg = (uint32_t)sig_is_one(c->in[1]) * 2u +
                   (uint32_t)sig_is_one(c->in[0]);
    uint16_t v = bus_get_word(c, 2);
    if (reg == 0u) st->block = v & (OHL_DISK_BLOCKS - 1u);
    else if (reg == 1u) st->offset = v & (OHL_DISK_BLOCK_WORDS - 1u);
    else if (reg == 2u && st->loaded)
        st->disk[st->block * (uint32_t)OHL_DISK_BLOCK_WORDS + st->offset] = v;
}

Component *disk16_create(const char *name)
{
    Disk16Data *st = calloc(1, sizeof(*st));
    if (!st) abort();
    Component *c = component_create(name, "DISK16", 20, 16,
                                    disk16_eval, disk16_clock, st, disk16_destroy);
    if (!c) abort();
    return c;
}

int disk16_load_file(Component *disk, const char *disk_filename)
{
    if (!disk || strcmp(disk->kind, "DISK16") != 0 || !disk_filename) return -1;
    Disk16Data *st = (Disk16Data *)disk->data;
    if (read_disk_words(disk_filename, st->disk, OHL_DISK_WORDS) != 0) {
        st->loaded = 0;
        return -1;
    }
    st->loaded = 1;
    st->block = 0;
    st->offset = 0;
    return 0;
}

int disk16_read_word(const Component *disk, uint16_t block, uint16_t offset,
                     uint16_t *out)
{
    if (!disk || strcmp(disk->kind, "DISK16") != 0 || !out) return -1;
    Disk16Data *st = (Disk16Data *)disk->data;
    if (!st->loaded || block >= OHL_DISK_BLOCKS || offset >= OHL_DISK_BLOCK_WORDS)
        return -1;
    *out = st->disk[block * (uint32_t)OHL_DISK_BLOCK_WORDS + offset];
    return 0;
}

int system_load_disk_image(Component *ram, Component *disk,
                           const char *disk_filename)
{
    if (disk16_load_file(disk, disk_filename) != 0) return -1;
    /* Boot sector -> RAM 0..127; FS directory words -> RAM 128..140 */
    if (ram16_load_block(ram, disk_filename, 0, 0, 128) != 0) return -1;
    if (ram16_load_block(ram, disk_filename, 1, 128, 13) != 0) return -1;
    return 0;
}

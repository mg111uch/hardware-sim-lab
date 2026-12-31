#include "sram_tiles.h"
#include <string.h>

void sram_tiles_init(SramTiles *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
}

void sram_tiles_clear(SramTiles *s)
{
    if (!s) return;
    memset(s->mem, 0, sizeof(s->mem));
    s->reads = 0;
    s->writes = 0;
    memset(s->bank_access, 0, sizeof(s->bank_access));
}

int sram_tiles_read(SramTiles *s, uint16_t addr, uint16_t *out)
{
    if (!s || !out || addr >= SRAM_WORDS) return -1;
    uint16_t bank = (uint16_t)(addr & (SRAM_BANKS - 1));
    uint16_t off = (uint16_t)(addr >> 2);
    *out = s->mem[bank][off];
    s->reads++;
    s->bank_access[bank]++;
    return 0;
}

int sram_tiles_write(SramTiles *s, uint16_t addr, uint16_t word)
{
    if (!s || addr >= SRAM_WORDS) return -1;
    uint16_t bank = (uint16_t)(addr & (SRAM_BANKS - 1));
    uint16_t off = (uint16_t)(addr >> 2);
    s->mem[bank][off] = word;
    s->writes++;
    s->bank_access[bank]++;
    return 0;
}

int sram_tiles_read_block(SramTiles *s, uint16_t addr, uint16_t *dst, int words)
{
    if (!s || !dst || words < 0 || (int)addr + words > SRAM_WORDS) return -1;
    for (int i = 0; i < words; i++) {
        uint16_t w = 0;
        if (sram_tiles_read(s, (uint16_t)(addr + i), &w) != 0) return -1;
        dst[i] = w;
    }
    return 0;
}

int sram_tiles_write_block(SramTiles *s, uint16_t addr, const uint16_t *src,
                           int words)
{
    if (!s || !src || words < 0 || (int)addr + words > SRAM_WORDS) return -1;
    for (int i = 0; i < words; i++) {
        if (sram_tiles_write(s, (uint16_t)(addr + i), src[i]) != 0) return -1;
    }
    return 0;
}

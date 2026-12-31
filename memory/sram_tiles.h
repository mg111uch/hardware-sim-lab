#ifndef OHL_SRAM_TILES_H
#define OHL_SRAM_TILES_H

#include <stdint.h>

/* Banked on-chip SRAM for the tiny LLM tile pipeline.
 * 4 banks x 512 x 16-bit words = 2048 words = 4096 bytes.
 * Logical word address maps low bits to bank (addr & 3) and high bits to
 * offset (addr >> 2), so sequential bursts use all four banks round-robin. */
#define SRAM_BANKS      4
#define SRAM_BANK_WORDS 512
#define SRAM_WORDS      (SRAM_BANKS * SRAM_BANK_WORDS)

typedef struct {
    uint16_t mem[SRAM_BANKS][SRAM_BANK_WORDS];
    uint32_t reads;
    uint32_t writes;
    uint32_t bank_access[SRAM_BANKS];
} SramTiles;

void sram_tiles_init(SramTiles *s);
void sram_tiles_clear(SramTiles *s);
int  sram_tiles_read(SramTiles *s, uint16_t addr, uint16_t *out);
int  sram_tiles_write(SramTiles *s, uint16_t addr, uint16_t word);
int  sram_tiles_read_block(SramTiles *s, uint16_t addr, uint16_t *dst, int words);
int  sram_tiles_write_block(SramTiles *s, uint16_t addr, const uint16_t *src,
                            int words);

#endif

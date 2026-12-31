#ifndef OHL_FPGA_BLOCK_H
#define OHL_FPGA_BLOCK_H

#include "component.h"
#include <stdint.h>

/* CPU-attached programmable FPGA block — 20-in/17-out XPU-compatible bus:
 *   in[0..15]  = 16-bit data word
 *   in[16]     = load_w   (program all 4 LUT tables / legacy nibble routing)
 *   in[17]     = load_a   (write data to BRAM[wr_ptr++], 256x16)
 *   in[18]     = exec     (evaluate programmed fabric against BRAM[rd_ptr])
 *   in[19]     = read     (drive BRAM[data & 0xFF] onto out[0..15])
 *   out[0..15] = result/read word, out[16] = done
 *
 * Internals (visible in hierarchy): 4 programmable LUT4 + 4 FDCE tiles,
 * 1 BRAM16, 1 REG16 result register, 2 PC16 pointers (write/read pointer),
 * DFF done.  Programmable node map (90 nodes):
 *   0..15  data input bits            16..19 FF outputs Q0..Q3
 *   20..35 BRAM[rd_ptr] bits          36..51 result register bits
 *   52..67 write pointer bits         68..83 read pointer bits
 *   84..87 LUT outputs                88 const0, 89 const1 */
#define FPGA_TILES       4
#define FPGA_NODES       90
#define FPGA_NODE_DATA0  0
#define FPGA_NODE_FF0    16
#define FPGA_NODE_BRAM0  20
#define FPGA_NODE_REG0   36
#define FPGA_NODE_WRP0   52
#define FPGA_NODE_RDP0   68
#define FPGA_NODE_LUT0   84
#define FPGA_NODE_ZERO   88
#define FPGA_NODE_ONE    89

typedef struct {
    uint16_t lut[FPGA_TILES];
    uint8_t  lut_in[FPGA_TILES][4];
    uint8_t  ff_d[FPGA_TILES];
    uint8_t  ff_ce[FPGA_TILES];
    uint8_t  ff_clr[FPGA_TILES];
    uint8_t  out_sel[4]; /* result nibble bit k source node */
} FpgaBlockConfig;

Component *fpga_block_create(const char *name);
void fpga_block_config_default(FpgaBlockConfig *cfg); /* legacy nibble mode */
int  fpga_block_configure(Component *fpga, const FpgaBlockConfig *cfg);
int  fpga_block_get_config(const Component *fpga, FpgaBlockConfig *cfg);

int      fpga_block_set_lut(Component *fpga, int tile, uint16_t table);
uint16_t fpga_block_get_lut(const Component *fpga, int tile);
int      fpga_block_set_lut_in(Component *fpga, int tile, int pin, int node);
int      fpga_block_set_ff_d(Component *fpga, int tile, int node);
int      fpga_block_set_ff_ce(Component *fpga, int tile, int node);
int      fpga_block_set_ff_clr(Component *fpga, int tile, int node);
int      fpga_block_set_out(Component *fpga, int bit, int node);
void     fpga_block_tick(Component *fpga);
uint16_t fpga_block_eval_result(Component *fpga);
Signal   fpga_block_node_value(const Component *fpga, int node);
Signal   fpga_block_ff_value(const Component *fpga, int tile);
void     fpga_block_force_ff(Component *fpga, int tile, Signal q);
void     fpga_block_set_reg(Component *fpga, uint16_t value);
uint16_t fpga_block_get_reg(const Component *fpga);
void     fpga_block_set_wr_ptr(Component *fpga, uint16_t value);
void     fpga_block_set_rd_ptr(Component *fpga, uint16_t value);
uint16_t fpga_block_rd_ptr(const Component *fpga);

/* Legacy XPU bus helpers (preserved; load_w installs legacy nibble config) */
void     fpga_block_load_w(Component *fpga, uint16_t table);
void     fpga_block_load_a(Component *fpga, uint16_t word);
void     fpga_block_exec(Component *fpga, uint16_t addr);
void     fpga_block_read(Component *fpga, uint16_t addr);
void     fpga_block_write_word(Component *fpga, uint16_t addr, uint16_t word);
int      fpga_block_read_word(Component *fpga, uint16_t addr, uint16_t *out);
void     fpga_block_clear(Component *fpga);
int      fpga_block_done(const Component *fpga);
uint16_t fpga_block_result(const Component *fpga);
uint16_t fpga_block_table(const Component *fpga);
uint16_t fpga_block_wr_ptr(const Component *fpga);

#endif

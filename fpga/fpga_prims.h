#ifndef OHL_FPGA_PRIMS_H
#define OHL_FPGA_PRIMS_H

#include "component.h"
#include <stdint.h>

/* Minimal FPGA fabric primitives, built on OHL's 4-state signal engine.
 * No external tools/libraries; every primitive is a normal Component that
 * can be composed into circuits and simulated in the C core / browser. */

/* LUT4: 4-input lookup table.
 *   in[0..3]  = address bits (i0 = bit 0 .. i3 = bit 3)
 *   out[0]    = table[index] bit
 * 4-state X/Z inputs propagate X unless both possible values agree. */
Component *lut4_create(const char *name, uint16_t table);
int        lut4_set_table(Component *lut, uint16_t table);
uint16_t   lut4_get_table(const Component *lut);

/* FDCE: D flip-flop with clock-enable and synchronous clear.
 *   in[0] = D, in[1] = CE (active high), in[2] = CLR (active high, sync)
 *   out[0] = Q
 * Priority: CLR > CE > hold. Initial Q = SIG_X. */
Component *fdce_create(const char *name);
void       fdce_force(Component *ff, Signal q);
Signal     fdce_value(const Component *ff);

/* BRAM: synchronous single-port block RAM (read-first).
 * Generic port map (addr_bits A, width W):
 *   in[0..A-1]          = addr
 *   in[A..A+W-1]        = din
 *   in[A+W]             = we (active high)
 *   in[A+W+1]           = ce (active high)
 *   out[0..W-1]         = dout (registered read; updated on clock when ce)
 * On a clock with ce=1: read old mem[addr] to dout; if we=1 write din to
 * mem[addr] (read-first, matching vse/fpga/rtl.py vse_sram_bank semantics).
 * bram16_create() is the OHL-16 default: 256 x 16-bit (A=8, W=16). */
Component *bram_create(const char *name, uint32_t addr_bits, uint32_t width);
Component *bram16_create(const char *name);
int        bram_write_word(Component *bram, uint32_t addr, uint32_t value);
int        bram_read_word(const Component *bram, uint32_t addr, uint32_t *out);
uint32_t   bram_width(const Component *bram);
uint32_t   bram_words(const Component *bram);

#endif

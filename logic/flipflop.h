#ifndef OHL_FLIPFLOP_H
#define OHL_FLIPFLOP_H

#include "component.h"
#include <stdint.h>

/* Edge-triggered 1-bit D flip-flop: in[0] = D, out[0] = Q.
 * At each clock edge Q <- D; between edges Q holds its value.
 * Internal NAND network is modelled abstractly at L1; a gate-level latch
 * decomposition will arrive with sequential feedback support in M2. */
Component *dff_create(const char *name);
void       dff_force(Component *dff, Signal q);

/* Edge-triggered 8-bit register: in[0..7] = D, out[0..7] = Q (LSB = bit 0). */
Component *reg8_create(const char *name);
void       reg8_force(Component *reg, uint8_t value);
uint8_t    reg8_value(const Component *reg); /* returns 0 if any bit is unknown */

#endif

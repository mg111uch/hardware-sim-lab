#ifndef OHL_BUS_H
#define OHL_BUS_H

#include "component.h"
#include <stdint.h>

/* 16-bit shared bus with N tri-state drivers.
 * in[d*16 + bit] = driver d, bit; out[bit] = resolved bus bit.
 * Resolution: no non-Z driver -> SIG_Z; drivers disagree or any X -> SIG_X;
 * all non-Z drivers agree -> that value. */
Component *bus16_create(const char *name, uint32_t n_drivers);

/* 16-bit address decoder: in[0..15] = address,
 * out[0] = cs_ram (0x0000..0x00FF),
 * out[1] = cs_disk (0xFF00..0xFF03, memory-mapped disk registers),
 * out[2] = cs_none. Unknown address bits produce SIG_X selects. */
Component *addr_decoder16_create(const char *name);

/* Helpers for 16-bit buses made of 16 Signal ports */
void bus_set_word(Component *c, uint32_t port_base, uint16_t v);
void bus_drive_word(Component *c, uint32_t port_base, uint16_t v);
uint16_t bus_get_word(const Component *c, uint32_t port_base);
uint16_t bus_out_word(const Component *c, uint32_t port_base);
int bus_word_known(const Component *c, uint32_t port_base);

#endif

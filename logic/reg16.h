#ifndef OHL_REG16_H
#define OHL_REG16_H

#include "component.h"
#include <stdint.h>

/* 16-bit edge-triggered register: in[0..15]=D, in[16]=we; out[0..15]=Q */
Component *reg16_create(const char *name);
void       reg16_force(Component *reg, uint16_t value);
uint16_t   reg16_value(const Component *reg);

/* 16-bit instruction register: in[0..15]=D, in[16]=ce; out[0..15]=Q */
Component *ir16_create(const char *name);

/* 16-bit program counter: in[0..15]=D, in[16]=load, in[17]=inc;
 * on clock: load ? D : (inc ? Q+1 : Q); out[0..15]=Q */
Component *pc16_create(const char *name);
void       pc16_force(Component *pc, uint16_t value);
uint16_t   pc16_value(const Component *pc);

/* 4x16-bit register file (sequential compound of four reg16 + 4:1 muxes):
 * in[0..15]=data_in, in[16..17]=dst_sel, in[18]=we,
 * in[19..20]=src_a_sel, in[21..22]=src_b_sel, in[23]=oe_a, in[24]=oe_b
 * out[0..15]=data_a, out[16..31]=data_b (SIG_Z when oe = 0) */
Component *regfile4x16_create(const char *name);
void       regfile4x16_force(Component *rf, int reg, uint16_t value);
uint16_t   regfile4x16_value(const Component *rf, int reg);

#endif

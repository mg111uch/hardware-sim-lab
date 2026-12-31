#ifndef OHL_ALU_H
#define OHL_ALU_H

#include "circuit.h"
#include <stdint.h>

/* 8-bit ripple-carry adder built exclusively from NAND gates and wires.
 * sum[i] = (a[i] xor b[i]) xor carry[i]; carry[i+1] = majority(a[i],b[i],carry[i]).
 * Z flag is high when the 8-bit sum is zero; C flag is carry-out. */
typedef struct {
    Component *a_in[8];   /* BUF primary inputs (LSB = bit 0) */
    Component *b_in[8];
    Component *cin_in;
    Component *sum[8];    /* output signals (LSB = bit 0) */
    Component *cout;
    Component *z_flag;
} Adder8;

Adder8 *adder8_build(Circuit *c, const char *prefix);
void    adder8_destroy(Adder8 *ad); /* frees descriptor only; circuit owns components */
void    adder8_drive(Adder8 *ad, uint8_t a, uint8_t b, int cin);
uint8_t adder8_read(const Adder8 *ad, int *carry_out, int *zero_flag);

#endif

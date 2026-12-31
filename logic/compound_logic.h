#ifndef OHL_COMPOUND_LOGIC_H
#define OHL_COMPOUND_LOGIC_H

#include "component.h"

/* Hierarchical compound components built from smaller components:
 *   NAND gates -> half adder -> full adder -> 8-bit adder -> 16-bit adder -> 16-bit ALU
 *
 * Half adder:  2 in (a,b),        2 out (sum, carry)
 * Full adder:  3 in (a,b,cin),    2 out (sum, cout)
 * Adder8:     17 in (a[8],b[8],cin), 9 out (sum[8], cout)
 * Adder16:    33 in (a[16],b[16],cin), 17 out (sum[16], cout)
 * ALU16:      36 in (a[16]=0..15, b[16]=16..31, op[3]=32..34, cin=35)
 *             19 out (result[16]=0..15, Z=16, C=17, N=18)
 *             op: 0=ADD, 1=SUB, 2=AND, 3=OR, 4=XOR
 */
Component *half_adder_create(const char *name);
Component *full_adder_create(const char *name);
Component *adder8_compound_create(const char *name);
Component *adder16_create(const char *name);
Component *alu16_create(const char *name);

#endif

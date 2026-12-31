#ifndef OHL_GATES_H
#define OHL_GATES_H

#include "component.h"

/* Every non-NAND gate is functionally derived from NAND:
 *   NOT(a)   = NAND(a,a)
 *   AND(a,b) = NOT(NAND(a,b))
 *   OR(a,b)  = NAND(NOT(a), NOT(b))
 *   XOR(a,b) = NAND(NAND(a,NAND(a,b)), NAND(b,NAND(a,b)))
 *   NOR(a,b) = NOT(OR(a,b))
 */
typedef enum {
    G_NAND = 0,
    G_NOT,
    G_AND,
    G_OR,
    G_XOR,
    G_NOR,
    G_BUF
} GateKind;

Component *gate_create(const char *name, GateKind kind);
const char *gate_kind_name(GateKind kind);

#endif

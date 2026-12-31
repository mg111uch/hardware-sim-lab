#ifndef OHL_CLOCK_H
#define OHL_CLOCK_H

#include "circuit.h"
#include <stdio.h>

/* Advances the circuit by n clock cycles. Returns 0 on success. */
int  clock_step(Circuit *c, uint64_t n);
void clock_info(const Circuit *c, FILE *out);

#endif

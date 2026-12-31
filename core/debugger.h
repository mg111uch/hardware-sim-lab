#ifndef OHL_DEBUGGER_H
#define OHL_DEBUGGER_H

#include "circuit.h"
#include <stdio.h>

/* Dumps every component's current input and output signals. */
void debugger_dump(const Circuit *c, FILE *out);

/* Prints an 8-bit bus (LSB = bus[0]) as binary and hex. */
void debugger_bus8(const char *label, Component **bus, FILE *out);

#endif

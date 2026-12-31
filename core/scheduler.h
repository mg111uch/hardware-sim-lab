#ifndef OHL_SCHEDULER_H
#define OHL_SCHEDULER_H

#include "circuit.h"

/* Kahn topological sort over combinational dependencies.
 * Outputs of sequential components are treated as primary sources during
 * combinational evaluation, which breaks state-holding feedback loops. */
int scheduler_topo_order(Circuit *c);

#endif

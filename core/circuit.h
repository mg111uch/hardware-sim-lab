#ifndef OHL_CIRCUIT_H
#define OHL_CIRCUIT_H

#include "component.h"
#include <stddef.h>
#include <stdint.h>

/* A wire connects exactly one output port to one input port.
 * Multiple drivers on the same input port are rejected. */
typedef struct {
    Component *src;
    uint32_t   src_port;
    Component *dst;
    uint32_t   dst_port;
} Wire;

typedef struct {
    Component **comps;
    size_t      n_comps, cap_comps;
    Wire       *wires;
    size_t      n_wires, cap_wires;
    size_t     *order;       /* topological evaluation order */
    size_t      n_order;
    char      **strings;     /* owned name arena for generated components */
    size_t      n_strings, cap_strings;
    uint64_t    cycles;
    uint32_t    max_settle;  /* convergence limit, default 16 */
} Circuit;

Circuit   *circuit_create(void);
void       circuit_destroy(Circuit *c);
/* Copies a string into the circuit's arena (freed with circuit_destroy). */
const char *circuit_strdup(Circuit *c, const char *s);

/* Transfers ownership of comp to the circuit. Returns comp (or NULL on error). */
Component *circuit_add(Circuit *c, Component *comp);
int        circuit_connect(Circuit *c, Component *src, uint32_t sp,
                           Component *dst, uint32_t dp);
int        circuit_remove_wire(Circuit *c, size_t index);
int        circuit_remove_component(Circuit *c, Component *comp);

/* Builds the deterministic topological evaluation order.
 * Returns 0 on success, -1 if a combinational loop exists. */
int        circuit_schedule(Circuit *c);

/* Evaluates combinational logic to a stable state without a clock edge.
 * Useful for initializing a circuit's combinational outputs. */
int        circuit_settle(Circuit *c);

/* Settles combinational logic, then applies all clock edges simultaneously.
 * Returns 0 on success, -1 if evaluation did not converge. */
int        circuit_step(Circuit *c);

void       circuit_reset(Circuit *c);

#endif

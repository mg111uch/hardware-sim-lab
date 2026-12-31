#ifndef OHL_COMPONENT_H
#define OHL_COMPONENT_H

#include "signal.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct Component Component;

/* Combinational evaluation: reads in[], writes out[]. May be NULL for
 * purely sequential components whose outputs only change on clock edges. */
typedef void (*EvalFn)(Component *c);

/* Clock-edge update: reads in[], updates internal state and out[].
 * NULL marks a combinational component. */
typedef void (*ClockFn)(Component *c);

typedef void (*DestroyFn)(void *data);

struct Component {
    const char *name;
    const char *kind;
    uint32_t    n_in;
    uint32_t    n_out;
    Signal     *in;
    Signal     *out;
    EvalFn      eval;
    ClockFn     clock;
    void       *data;
    DestroyFn   destroy;
    bool        is_compound;
    void *owner; /* Circuit* that owns this component, set by circuit_add */
};

Component *component_create(const char *name, const char *kind,
                            uint32_t n_in, uint32_t n_out,
                            EvalFn eval, ClockFn clock,
                            void *data, DestroyFn destroy);
void component_destroy(Component *c);
void component_set_in(Component *c, uint32_t port, Signal s);
Signal component_out(const Component *c, uint32_t port);
int  component_is_sequential(const Component *c);

#endif

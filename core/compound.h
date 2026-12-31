#ifndef OHL_COMPOUND_H
#define OHL_COMPOUND_H

#include "circuit.h"
#include "component.h"

/* A compound component wraps an internal subcircuit built from smaller
 * components. Boundary BUFs map the parent's in[]/out[] ports onto signals
 * inside the subcircuit; eval() settles the subcircuit deterministically.
 * Sequential compounds may attach a custom clock() via compound_set_clock(). */
typedef struct {
    Circuit    *sub;
    Component **in_ports;   /* n_in boundary BUFs */
    Component **out_ports;  /* n_out boundary BUFs */
    void       *user;       /* optional block-private state */
    void      (*destroy_user)(void *user);
} CompoundData;

CompoundData *compound_data(const Component *c);
Component *compound_create(const char *name, const char *kind,
                           uint32_t n_in, uint32_t n_out, Circuit *sub,
                           Component **in_ports, Component **out_ports);
void compound_set_clock(Component *c, ClockFn clock);
void compound_set_eval(Component *c, EvalFn eval);
void compound_set_user(Component *c, void *user, void (*destroy_user)(void *));

/* Helpers for building a subcircuit's boundary */
Component *compound_in(Circuit *sub, const char *name);
Component *compound_out(Circuit *sub, const char *name,
                        Component *src, uint32_t src_port);

#endif

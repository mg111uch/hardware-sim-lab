#include "compound.h"
#include "gates.h"
#include "signal.h"

#include <stdlib.h>

CompoundData *compound_data(const Component *c)
{
    return c && c->is_compound ? (CompoundData *)c->data : NULL;
}

static void compound_destroy(void *data)
{
    CompoundData *cd = (CompoundData *)data;
    if (!cd) return;
    if (cd->destroy_user && cd->user) cd->destroy_user(cd->user);
    free(cd->in_ports);
    free(cd->out_ports);
    circuit_destroy(cd->sub);
    free(cd);
}

static void compound_eval(Component *c)
{
    CompoundData *cd = compound_data(c);
    if (!cd) return;
    for (uint32_t i = 0; i < c->n_in; i++)
        component_set_in(cd->in_ports[i], 0, c->in[i]);
    (void)circuit_settle(cd->sub);
    for (uint32_t i = 0; i < c->n_out; i++)
        c->out[i] = cd->out_ports[i]->out[0];
}

Component *compound_create(const char *name, const char *kind,
                           uint32_t n_in, uint32_t n_out, Circuit *sub,
                           Component **in_ports, Component **out_ports)
{
    CompoundData *cd = calloc(1, sizeof(*cd));
    if (!cd) abort();
    cd->sub = sub;
    cd->in_ports = calloc(n_in ? n_in : 1, sizeof(*cd->in_ports));
    cd->out_ports = calloc(n_out ? n_out : 1, sizeof(*cd->out_ports));
    if (!cd->in_ports || !cd->out_ports) abort();
    for (uint32_t i = 0; i < n_in; i++)  cd->in_ports[i]  = in_ports[i];
    for (uint32_t i = 0; i < n_out; i++) cd->out_ports[i] = out_ports[i];
    Component *c = component_create(name, kind, n_in, n_out,
                                    compound_eval, NULL, cd, compound_destroy);
    if (!c) abort();
    c->is_compound = true;
    return c;
}

void compound_set_clock(Component *c, ClockFn clock)
{
    if (c) c->clock = clock;
}

void compound_set_eval(Component *c, EvalFn eval)
{
    if (c) c->eval = eval;
}

void compound_set_user(Component *c, void *user, void (*destroy_user)(void *))
{
    CompoundData *cd = compound_data(c);
    if (!cd) return;
    cd->user = user;
    cd->destroy_user = destroy_user;
}

Component *compound_in(Circuit *sub, const char *name)
{
    Component *b = gate_create(circuit_strdup(sub, name), G_BUF);
    if (!circuit_add(sub, b)) abort();
    return b;
}

Component *compound_out(Circuit *sub, const char *name,
                        Component *src, uint32_t src_port)
{
    Component *b = gate_create(circuit_strdup(sub, name), G_BUF);
    if (!circuit_add(sub, b)) abort();
    if (circuit_connect(sub, src, src_port, b, 0) != 0) abort();
    return b;
}

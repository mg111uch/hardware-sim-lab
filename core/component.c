#include "component.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) abort();
    return p;
}

Component *component_create(const char *name, const char *kind,
                            uint32_t n_in, uint32_t n_out,
                            EvalFn eval, ClockFn clock,
                            void *data, DestroyFn destroy)
{
    Component *c = xmalloc(sizeof(*c));
    c->name    = name;
    c->kind    = kind;
    c->n_in    = n_in;
    c->n_out   = n_out;
    c->in      = xmalloc((size_t)n_in * sizeof(Signal));
    c->out     = xmalloc((size_t)n_out * sizeof(Signal));
    c->eval    = eval;
    c->clock   = clock;
    c->data    = data;
    c->destroy = destroy;
    c->is_compound = false;
    c->owner = NULL;

    for (uint32_t i = 0; i < n_in; i++)  c->in[i]  = SIG_X;
    for (uint32_t i = 0; i < n_out; i++) c->out[i] = SIG_X;
    return c;
}

void component_destroy(Component *c)
{
    if (!c) return;
    if (c->destroy && c->data) c->destroy(c->data);
    free(c->in);
    free(c->out);
    free(c);
}

void component_set_in(Component *c, uint32_t port, Signal s)
{
    assert(c && port < c->n_in);
    c->in[port] = s;
}

Signal component_out(const Component *c, uint32_t port)
{
    assert(c && port < c->n_out);
    return c->out[port];
}

int component_is_sequential(const Component *c)
{
    return c && c->clock != NULL;
}

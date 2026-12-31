#include "circuit.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) abort();
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) abort();
    return q;
}

Circuit *circuit_create(void)
{
    Circuit *c = calloc(1, sizeof(*c));
    if (!c) abort();
    c->max_settle = 16;
    return c;
}

void circuit_destroy(Circuit *c)
{
    if (!c) return;
    for (size_t i = 0; i < c->n_comps; i++) component_destroy(c->comps[i]);
    for (size_t i = 0; i < c->n_strings; i++) free(c->strings[i]);
    free(c->strings);
    free(c->comps);
    free(c->wires);
    free(c->order);
    free(c);
}

const char *circuit_strdup(Circuit *c, const char *s)
{
    if (!c || !s) return NULL;
    if (c->n_strings == c->cap_strings) {
        c->cap_strings = c->cap_strings ? c->cap_strings * 2 : 32;
        c->strings = xrealloc(c->strings, c->cap_strings * sizeof(*c->strings));
    }
    size_t len = strlen(s) + 1;
    char *copy = xmalloc(len);
    memcpy(copy, s, len);
    c->strings[c->n_strings++] = copy;
    return copy;
}

static int contains(const Circuit *c, const Component *comp)
{
    for (size_t i = 0; i < c->n_comps; i++)
        if (c->comps[i] == comp) return 1;
    return 0;
}

Component *circuit_add(Circuit *c, Component *comp)
{
    if (!c || !comp || contains(c, comp)) return NULL;
    if (c->n_comps == c->cap_comps) {
        c->cap_comps = c->cap_comps ? c->cap_comps * 2 : 16;
        c->comps = xrealloc(c->comps, c->cap_comps * sizeof(*c->comps));
    }
    comp->owner = c;
    c->comps[c->n_comps++] = comp;
    free(c->order);
    c->order = NULL;
    c->n_order = 0;
    return comp;
}

int circuit_connect(Circuit *c, Component *src, uint32_t sp,
                    Component *dst, uint32_t dp)
{
    if (!c || !src || !dst) return -1;
    if (!contains(c, src) || !contains(c, dst)) return -1;
    if (sp >= src->n_out || dp >= dst->n_in) return -1;
    for (size_t i = 0; i < c->n_wires; i++)
        if (c->wires[i].dst == dst && c->wires[i].dst_port == dp) return -1;
    if (c->n_wires == c->cap_wires) {
        c->cap_wires = c->cap_wires ? c->cap_wires * 2 : 32;
        c->wires = xrealloc(c->wires, c->cap_wires * sizeof(*c->wires));
    }
    c->wires[c->n_wires].src      = src;
    c->wires[c->n_wires].src_port = sp;
    c->wires[c->n_wires].dst      = dst;
    c->wires[c->n_wires].dst_port = dp;
    c->n_wires++;
    free(c->order);
    c->order = NULL;
    c->n_order = 0;
    return 0;
}

int circuit_remove_wire(Circuit *c, size_t index)
{
    if (!c || index >= c->n_wires) return -1;
    for (size_t i = index + 1; i < c->n_wires; i++)
        c->wires[i - 1] = c->wires[i];
    c->n_wires--;
    free(c->order);
    c->order = NULL;
    c->n_order = 0;
    return 0;
}

int circuit_remove_component(Circuit *c, Component *comp)
{
    if (!c || !comp) return -1;
    size_t idx = 0;
    while (idx < c->n_comps && c->comps[idx] != comp) idx++;
    if (idx == c->n_comps) return -1;

    for (size_t i = c->n_wires; i > 0; i--) {
        if (c->wires[i - 1].src == comp || c->wires[i - 1].dst == comp)
            (void)circuit_remove_wire(c, i - 1);
    }
    component_destroy(comp);
    for (size_t i = idx + 1; i < c->n_comps; i++)
        c->comps[i - 1] = c->comps[i];
    c->n_comps--;
    free(c->order);
    c->order = NULL;
    c->n_order = 0;
    return 0;
}

static void propagate_from(const Circuit *c, const Component *src)
{
    for (size_t i = 0; i < c->n_wires; i++) {
        if (c->wires[i].src == src)
            c->wires[i].dst->in[c->wires[i].dst_port] = src->out[c->wires[i].src_port];
    }
}

static int settle(Circuit *c)
{
    if (!c->order && circuit_schedule(c) != 0) return -1;

    Signal *prev = xmalloc(64 * sizeof(Signal));
    size_t prev_cap = 64;

    for (uint32_t iter = 0; iter < c->max_settle; iter++) {
        int changed = 0;
        for (size_t k = 0; k < c->n_order; k++) {
            Component *comp = c->comps[c->order[k]];
            if (comp->n_out > prev_cap) {
                prev_cap = comp->n_out;
                prev = xrealloc(prev, prev_cap * sizeof(Signal));
            }
            if (comp->n_out) memcpy(prev, comp->out, comp->n_out * sizeof(Signal));
            if (comp->eval) comp->eval(comp);
            if (comp->n_out && memcmp(prev, comp->out, comp->n_out * sizeof(Signal)) != 0)
                changed = 1;
            propagate_from(c, comp);
        }
        if (!changed) {
            free(prev);
            return 0;
        }
    }
    free(prev);
    return -1; /* oscillation or non-convergent network */
}

int circuit_settle(Circuit *c)
{
    return c ? settle(c) : -1;
}

int circuit_step(Circuit *c)
{
    if (!c) return -1;
    if (settle(c) != 0) return -1;

    /* Edge-triggered update: no wire propagation between components during
     * the clock phase, so every sequential element samples the same inputs. */
    for (size_t i = 0; i < c->n_comps; i++) {
        if (c->comps[i]->clock) c->comps[i]->clock(c->comps[i]);
    }
    for (size_t i = 0; i < c->n_comps; i++) {
        if (c->comps[i]->clock) propagate_from(c, c->comps[i]);
    }
    c->cycles++;
    return 0;
}

void circuit_reset(Circuit *c)
{
    if (!c) return;
    for (size_t i = 0; i < c->n_comps; i++) {
        Component *comp = c->comps[i];
        for (uint32_t p = 0; p < comp->n_in;  p++) comp->in[p]  = SIG_X;
        for (uint32_t p = 0; p < comp->n_out; p++) comp->out[p] = SIG_X;
    }
    c->cycles = 0;
    (void)settle(c);
}

#include "flipflop.h"
#include "signal.h"

#include <stdlib.h>

typedef struct {
    Signal q[8];
    uint32_t width;
} FFState;

static void ff_destroy(void *data) { free(data); }

static void dff_clock(Component *c)
{
    FFState *st = (FFState *)c->data;
    st->q[0] = c->in[0];
    c->out[0] = st->q[0];
}

static void reg8_clock(Component *c)
{
    FFState *st = (FFState *)c->data;
    for (uint32_t i = 0; i < 8; i++) {
        st->q[i] = c->in[i];
        c->out[i] = st->q[i];
    }
}

static FFState *ff_state_new(uint32_t width)
{
    FFState *st = calloc(1, sizeof(*st));
    if (!st) abort();
    st->width = width;
    for (uint32_t i = 0; i < width; i++) st->q[i] = SIG_X;
    return st;
}

Component *dff_create(const char *name)
{
    Component *c = component_create(name, "DFF", 1, 1, NULL, dff_clock,
                                    ff_state_new(1), ff_destroy);
    if (!c) abort();
    return c;
}

void dff_force(Component *dff, Signal q)
{
    if (!dff || !dff->data) return;
    FFState *st = (FFState *)dff->data;
    st->q[0] = q;
    dff->out[0] = q;
}

Component *reg8_create(const char *name)
{
    Component *c = component_create(name, "REG8", 8, 8, NULL, reg8_clock,
                                    ff_state_new(8), ff_destroy);
    if (!c) abort();
    return c;
}

void reg8_force(Component *reg, uint8_t value)
{
    if (!reg || !reg->data) return;
    FFState *st = (FFState *)reg->data;
    for (uint32_t i = 0; i < 8; i++) {
        st->q[i] = sig_from_bit((value >> i) & 1u);
        reg->out[i] = st->q[i];
    }
}

uint8_t reg8_value(const Component *reg)
{
    if (!reg || !reg->data) return 0;
    const FFState *st = (const FFState *)reg->data;
    uint8_t value = 0;
    for (uint32_t i = 0; i < 8; i++)
        if (sig_is_one(st->q[i])) value |= (uint8_t)(1u << i);
    return value;
}

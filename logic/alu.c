#include "alu.h"
#include "gates.h"
#include "signal.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

static Component *add_gate(Circuit *c, const char *name, GateKind k)
{
    Component *g = gate_create(circuit_strdup(c, name), k);
    if (!circuit_add(c, g)) abort();
    return g;
}

static void connect(Circuit *c, Component *src, Component *dst, uint32_t dp)
{
    if (circuit_connect(c, src, 0, dst, dp) != 0) abort();
}

typedef struct { Component *sum, *carry; } HalfAdder;

/* 5 NAND gates: XOR via 4 NANDs, AND via 1 inverted NAND. */
static HalfAdder half_adder(Circuit *c, const char *p,
                            Component *a, Component *b)
{
    Component *n  = add_gate(c, p, G_NAND);
    Component *na = add_gate(c, p, G_NAND);
    Component *nb = add_gate(c, p, G_NAND);
    Component *s  = add_gate(c, p, G_NAND);
    Component *ca = add_gate(c, p, G_NAND);

    connect(c, a, n, 0); connect(c, b, n, 1);
    connect(c, a, na, 0); connect(c, n, na, 1);
    connect(c, b, nb, 0); connect(c, n, nb, 1);
    connect(c, na, s, 0); connect(c, nb, s, 1);
    connect(c, n, ca, 0); connect(c, n, ca, 1);

    HalfAdder h = { s, ca };
    return h;
}

/* Two half adders plus a 3-NAND OR of the carry outputs. */
static void full_adder(Circuit *c, const char *p,
                       Component *a, Component *b, Component *cin,
                       Component **sum_out, Component **cout_out)
{
    HalfAdder h1 = half_adder(c, p, a, b);
    HalfAdder h2 = half_adder(c, p, h1.sum, cin);
    Component *cn1 = add_gate(c, p, G_NAND);
    Component *cn2 = add_gate(c, p, G_NAND);
    Component *co  = add_gate(c, p, G_NAND);

    connect(c, h1.carry, cn1, 0); connect(c, h1.carry, cn1, 1);
    connect(c, h2.carry, cn2, 0); connect(c, h2.carry, cn2, 1);
    connect(c, cn1, co, 0);       connect(c, cn2, co, 1);

    *sum_out  = h2.sum;
    *cout_out = co;
}

Adder8 *adder8_build(Circuit *c, const char *prefix)
{
    if (!c) return NULL;
    Adder8 *ad = calloc(1, sizeof(*ad));
    if (!ad) abort();

    char name[64];
    for (int i = 0; i < 8; i++) {
        snprintf(name, sizeof(name), "%s_a%d", prefix, i);
        ad->a_in[i] = add_gate(c, name, G_BUF);
        snprintf(name, sizeof(name), "%s_b%d", prefix, i);
        ad->b_in[i] = add_gate(c, name, G_BUF);
    }
    snprintf(name, sizeof(name), "%s_cin", prefix);
    ad->cin_in = add_gate(c, name, G_BUF);

    Component *carry = ad->cin_in;
    for (int i = 0; i < 8; i++) {
        snprintf(name, sizeof(name), "%s_fa%d_", prefix, i);
        Component *cout = NULL;
        full_adder(c, name, ad->a_in[i], ad->b_in[i], carry,
                   &ad->sum[i], &cout);
        carry = cout;
    }
    ad->cout = carry;

    /* Z = NOT(OR(sum[0..7])), built from NANDs only:
     * OR(x,y) = NAND(NAND(x,x), NAND(y,y)) */
    Component *level[8];
    for (int i = 0; i < 8; i++) level[i] = ad->sum[i];
    int n = 8;
    int layer = 0;
    while (n > 1) {
        int next = 0;
        for (int i = 0; i < n; i += 2) {
            snprintf(name, sizeof(name), "%s_or%d_%d_a", prefix, layer, next);
            Component *nx = add_gate(c, name, G_NAND);
            snprintf(name, sizeof(name), "%s_or%d_%d_b", prefix, layer, next);
            Component *ny = add_gate(c, name, G_NAND);
            snprintf(name, sizeof(name), "%s_or%d_%d", prefix, layer, next);
            Component *g = add_gate(c, name, G_NAND);
            connect(c, level[i], nx, 0);     connect(c, level[i], nx, 1);
            connect(c, level[i + 1], ny, 0); connect(c, level[i + 1], ny, 1);
            connect(c, nx, g, 0);            connect(c, ny, g, 1);
            level[next++] = g;
        }
        n = next;
        layer++;
    }
    snprintf(name, sizeof(name), "%s_z", prefix);
    ad->z_flag = add_gate(c, name, G_NAND);
    connect(c, level[0], ad->z_flag, 0);
    connect(c, level[0], ad->z_flag, 1);

    if (circuit_schedule(c) != 0) abort();
    return ad;
}

void adder8_destroy(Adder8 *ad)
{
    free(ad);
}

void adder8_drive(Adder8 *ad, uint8_t a, uint8_t b, int cin)
{
    assert(ad);
    for (int i = 0; i < 8; i++) {
        component_set_in(ad->a_in[i], 0, sig_from_bit((a >> i) & 1u));
        component_set_in(ad->b_in[i], 0, sig_from_bit((b >> i) & 1u));
    }
    component_set_in(ad->cin_in, 0, sig_from_bit(cin ? 1 : 0));
}

uint8_t adder8_read(const Adder8 *ad, int *carry_out, int *zero_flag)
{
    assert(ad);
    uint8_t result = 0;
    for (int i = 0; i < 8; i++)
        if (sig_is_one(ad->sum[i]->out[0])) result |= (uint8_t)(1u << i);
    if (carry_out) *carry_out = sig_is_one(ad->cout->out[0]);
    if (zero_flag) *zero_flag = sig_is_one(ad->z_flag->out[0]);
    return result;
}

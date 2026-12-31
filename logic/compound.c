#include "compound_logic.h"
#include "../core/compound.h"
#include "gates.h"

#include <stdio.h>
#include <stdlib.h>

static Component *g(Circuit *sub, const char *prefix, int idx, GateKind k)
{
    char buf[80];
    snprintf(buf, sizeof(buf), "%s_%d", prefix, idx);
    Component *c = gate_create(circuit_strdup(sub, buf), k);
    if (!circuit_add(sub, c)) abort();
    return c;
}
static void w(Circuit *sub, Component *src, uint32_t sp,
              Component *dst, uint32_t dp)
{
    if (circuit_connect(sub, src, sp, dst, dp) != 0) abort();
}
static Component *add_child(Circuit *sub, Component *child)
{
    /* Nested builders receive stack-owned names; copy into the parent circuit's
     * string pool so hierarchy inspection never sees dangling names. */
    if (child->name) child->name = circuit_strdup(sub, child->name);
    if (!circuit_add(sub, child)) abort();
    return child;
}
static Component *inp(Circuit *sub, const char *name)
{
    return compound_in(sub, name);
}
static Component *outp(Circuit *sub, const char *name,
                       Component *src, uint32_t sp)
{
    return compound_out(sub, name, src, sp);
}

/* Half adder from 5 NAND gates */
Component *half_adder_create(const char *name)
{
    Circuit *sub = circuit_create();
    Component *ia = inp(sub, "a"), *ib = inp(sub, "b");
    Component *in[2] = { ia, ib };

    Component *n  = g(sub, "nand", 0, G_NAND);
    Component *na = g(sub, "nand", 1, G_NAND);
    Component *nb = g(sub, "nand", 2, G_NAND);
    Component *s  = g(sub, "nand", 3, G_NAND);
    Component *c  = g(sub, "nand", 4, G_NAND);
    w(sub, ia, 0, n, 0);  w(sub, ib, 0, n, 1);
    w(sub, ia, 0, na, 0); w(sub, n, 0, na, 1);
    w(sub, ib, 0, nb, 0); w(sub, n, 0, nb, 1);
    w(sub, na, 0, s, 0);  w(sub, nb, 0, s, 1);
    w(sub, n, 0, c, 0);   w(sub, n, 0, c, 1);

    Component *outs[2] = { outp(sub, "sum", s, 0), outp(sub, "carry", c, 0) };
    return compound_create(name, "HALF_ADDER", 2, 2, sub, in, outs);
}

/* Full adder composed from two half adders + 3-NAND OR of carries */
Component *full_adder_create(const char *name)
{
    Circuit *sub = circuit_create();
    Component *ia = inp(sub, "a"), *ib = inp(sub, "b"), *ici = inp(sub, "cin");
    Component *in[3] = { ia, ib, ici };

    Component *ha1 = add_child(sub, half_adder_create("ha1"));
    Component *ha2 = add_child(sub, half_adder_create("ha2"));
    w(sub, ia, 0, ha1, 0);  w(sub, ib, 0, ha1, 1);
    w(sub, ha1, 0, ha2, 0); w(sub, ici, 0, ha2, 1);

    Component *cn1 = g(sub, "corr", 0, G_NAND);
    Component *cn2 = g(sub, "corr", 1, G_NAND);
    Component *co  = g(sub, "corr", 2, G_NAND);
    w(sub, ha1, 1, cn1, 0); w(sub, ha1, 1, cn1, 1);
    w(sub, ha2, 1, cn2, 0); w(sub, ha2, 1, cn2, 1);
    w(sub, cn1, 0, co, 0);  w(sub, cn2, 0, co, 1);

    Component *outs[2] = { outp(sub, "sum", ha2, 0), outp(sub, "cout", co, 0) };
    return compound_create(name, "FULL_ADDER", 3, 2, sub, in, outs);
}

/* 8-bit ripple-carry adder composed from 8 full adders */
Component *adder8_compound_create(const char *name)
{
    Circuit *sub = circuit_create();
    Component *in[17];
    char buf[32];
    for (int i = 0; i < 8; i++) {
        snprintf(buf, sizeof(buf), "a%d", i); in[i] = inp(sub, buf);
        snprintf(buf, sizeof(buf), "b%d", i); in[8 + i] = inp(sub, buf);
    }
    in[16] = inp(sub, "cin");

    Component *outs[9];
    Component *carry = in[16];
    uint32_t carry_port = 0;
    for (int i = 0; i < 8; i++) {
        snprintf(buf, sizeof(buf), "fa%d", i);
        Component *fa = add_child(sub, full_adder_create(buf));
        w(sub, in[i], 0, fa, 0);
        w(sub, in[8 + i], 0, fa, 1);
        w(sub, carry, carry_port, fa, 2);
        snprintf(buf, sizeof(buf), "sum%d", i);
        outs[i] = outp(sub, buf, fa, 0);
        carry = fa;
        carry_port = 1;
    }
    outs[8] = outp(sub, "cout", carry, carry_port);
    return compound_create(name, "ADDER8", 17, 9, sub, in, outs);
}

/* 16-bit adder composed from two 8-bit adders */
Component *adder16_create(const char *name)
{
    Circuit *sub = circuit_create();
    Component *in[33];
    char buf[32];
    for (int i = 0; i < 16; i++) {
        snprintf(buf, sizeof(buf), "a%d", i); in[i] = inp(sub, buf);
        snprintf(buf, sizeof(buf), "b%d", i); in[16 + i] = inp(sub, buf);
    }
    in[32] = inp(sub, "cin");

    Component *lo = add_child(sub, adder8_compound_create("add_lo"));
    Component *hi = add_child(sub, adder8_compound_create("add_hi"));
    for (int i = 0; i < 8; i++) {
        w(sub, in[i], 0, lo, (uint32_t)i);
        w(sub, in[16 + i], 0, lo, (uint32_t)(8 + i));
        w(sub, in[8 + i], 0, hi, (uint32_t)i);
        w(sub, in[24 + i], 0, hi, (uint32_t)(8 + i));
    }
    w(sub, in[32], 0, lo, 16);
    w(sub, lo, 8, hi, 16);

    Component *outs[17];
    char ob[32];
    for (int i = 0; i < 8; i++) {
        snprintf(ob, sizeof(ob), "sum%d", i);
        outs[i] = outp(sub, ob, lo, (uint32_t)i);
        snprintf(ob, sizeof(ob), "sum%d", i + 8);
        outs[i + 8] = outp(sub, ob, hi, (uint32_t)i);
    }
    outs[16] = outp(sub, "cout", hi, 8);
    return compound_create(name, "ADDER16", 33, 17, sub, in, outs);
}

static Component *and3(Circuit *sub, const char *p,
                       Component *x, int xi, Component *y, int yi,
                       Component *z, int zi)
{
    Component *a = g(sub, p, 0, G_AND);
    Component *b = g(sub, p, 1, G_AND);
    w(sub, x, (uint32_t)xi, a, 0); w(sub, y, (uint32_t)yi, a, 1);
    w(sub, a, 0, b, 0);           w(sub, z, (uint32_t)zi, b, 1);
    return b;
}

/* 16-bit ALU composed from adder16 + bitwise logic + control decode + flags */
Component *alu16_create(const char *name)
{
    Circuit *sub = circuit_create();
    Component *in[36];
    char buf[32];
    for (int i = 0; i < 16; i++) {
        snprintf(buf, sizeof(buf), "a%d", i); in[i] = inp(sub, buf);
        snprintf(buf, sizeof(buf), "b%d", i); in[16 + i] = inp(sub, buf);
    }
    for (int i = 0; i < 3; i++) {
        snprintf(buf, sizeof(buf), "op%d", i); in[32 + i] = inp(sub, buf);
    }
    in[35] = inp(sub, "cin");

    Component *op0 = in[32], *op1 = in[33], *op2 = in[34];
    Component *n0 = g(sub, "dec", 0, G_NOT);
    Component *n1 = g(sub, "dec", 1, G_NOT);
    Component *n2 = g(sub, "dec", 2, G_NOT);
    w(sub, op0, 0, n0, 0); w(sub, op1, 0, n1, 0); w(sub, op2, 0, n2, 0);

    Component *is_add = and3(sub, "addsel", n0,  0, n1,  0, n2,  0); /* 000 */
    Component *is_sub = and3(sub, "subsel", op0, 0, n1,  0, n2,  0); /* 001 */
    Component *is_and = and3(sub, "andsel", n0,  0, op1, 0, n2,  0); /* 010 */
    Component *is_or  = and3(sub, "orsel",  op0, 0, op1, 0, n2,  0); /* 011 */
    Component *is_xor = and3(sub, "xorsel", n0,  0, n1,  0, op2, 0); /* 100 */
    Component *arith_sel = g(sub, "dec", 5, G_OR);
    w(sub, is_add, 0, arith_sel, 0); w(sub, is_sub, 0, arith_sel, 1);

    Component *adder_cin = g(sub, "dec", 6, G_OR);
    w(sub, in[35], 0, adder_cin, 0); w(sub, is_sub, 0, adder_cin, 1);

    Component *add = add_child(sub, adder16_create("add16"));
    Component *beff[16], *andb[16], *orb[16], *xorb[16], *res[16];
    for (int i = 0; i < 16; i++) {
        char p[32];
        snprintf(p, sizeof(p), "beff%d", i);
        beff[i] = g(sub, p, 0, G_XOR);
        w(sub, in[16 + i], 0, beff[i], 0); w(sub, is_sub, 0, beff[i], 1);
        w(sub, in[i], 0, add, (uint32_t)i);
        w(sub, beff[i], 0, add, (uint32_t)(16 + i));

        snprintf(p, sizeof(p), "lop%d", i);
        andb[i] = g(sub, p, 0, G_AND);
        orb[i]  = g(sub, p, 1, G_OR);
        xorb[i] = g(sub, p, 2, G_XOR);
        w(sub, in[i], 0, andb[i], 0); w(sub, in[16 + i], 0, andb[i], 1);
        w(sub, in[i], 0, orb[i], 0);  w(sub, in[16 + i], 0, orb[i], 1);
        w(sub, in[i], 0, xorb[i], 0); w(sub, in[16 + i], 0, xorb[i], 1);

        /* 4-way result select */
        Component *t0 = g(sub, p, 3, G_AND);
        Component *t1 = g(sub, p, 4, G_AND);
        Component *t2 = g(sub, p, 5, G_AND);
        Component *t3 = g(sub, p, 6, G_AND);
        Component *u0 = g(sub, p, 7, G_OR);
        Component *u1 = g(sub, p, 8, G_OR);
        Component *r  = g(sub, p, 9, G_OR);
        w(sub, arith_sel, 0, t0, 0); w(sub, add, (uint32_t)i, t0, 1);
        w(sub, is_and, 0, t1, 0);   w(sub, andb[i], 0, t1, 1);
        w(sub, is_or, 0, t2, 0);    w(sub, orb[i], 0, t2, 1);
        w(sub, is_xor, 0, t3, 0);   w(sub, xorb[i], 0, t3, 1);
        w(sub, t0, 0, u0, 0); w(sub, t1, 0, u0, 1);
        w(sub, t2, 0, u1, 0); w(sub, t3, 0, u1, 1);
        w(sub, u0, 0, r, 0);  w(sub, u1, 0, r, 1);
        res[i] = r;
    }
    w(sub, adder_cin, 0, add, 32);

    /* Z = NOT(OR(result[0..15])) */
    Component *level[16];
    for (int i = 0; i < 16; i++) level[i] = res[i];
    int n = 16, layer = 0;
    while (n > 1) {
        int next = 0;
        for (int i = 0; i < n; i += 2) {
            Component *o = g(sub, "zor", layer * 16 + next, G_OR);
            w(sub, level[i], 0, o, 0); w(sub, level[i + 1], 0, o, 1);
            level[next++] = o;
        }
        n = next; layer++;
    }
    Component *z = g(sub, "zflag", 0, G_NOT);
    w(sub, level[0], 0, z, 0);
    Component *cflag = g(sub, "cflag", 0, G_AND);
    w(sub, add, 16, cflag, 0); w(sub, arith_sel, 0, cflag, 1);

    Component *outs[19];
    for (int i = 0; i < 16; i++) {
        snprintf(buf, sizeof(buf), "r%d", i);
        outs[i] = outp(sub, buf, res[i], 0);
    }
    outs[16] = outp(sub, "Z", z, 0);
    outs[17] = outp(sub, "C", cflag, 0);
    outs[18] = outp(sub, "N", res[15], 0);
    return compound_create(name, "ALU16", 36, 19, sub, in, outs);
}
